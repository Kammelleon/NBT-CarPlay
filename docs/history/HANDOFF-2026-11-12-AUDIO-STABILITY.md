# Handoff 2026-11-12: Android Auto sound, stability, input delay

Status after the sessions of 11 and 12.11.2026. Everything described here is installed on the car unless
noted otherwise. The installer (`installer/payload`, exe) is **not** at this state.

## Access (short)

- Car: start `.local\nbt_ssh_session.py` in a terminal tab, the user types the root password. Requests via
  `.local\nbt_request.py "cmd" [--input-file] [--output-file] [--timeout]` with a Python 3 (e.g. `NBT_PYTHON`).
- The connection to the car is poor: fetch everything needed in **one** request and evaluate it offline.
- VM `qnx-build` (192.168.56.10): if not reachable, in the VM console
  `slay dhcp.client; ifconfig en0 192.168.56.10; /usr/sbin/sshd`. ssh with host alias `qnx-build`, `-F .local\ssh_config`,
  `-o HostKeyAlias=192.168.56.10`, key `qnx_vm_rsa` (path see memory `nbt-vm-and-vehicle-access`).
- Building: copy sources to `/tmp/rec/`, `sh /tmp/rec/b.sh` (from `build-rec.sh`: `oneplus_native` against
  `~/.nbt-build/aa-session-20261106T014542Z-f41e2ba1`, plus `native_service`). Single programs with
  `qcc -V4.4.2,gcc_ntox86 -O2 -Wall -Wextra <file>.c -o <name>`. For the plugin see `scripts/build-qnx.sh` (HMI libs in
  `~/.nbt-build/idrive-hello-20261105`).
- Deploying: `scripts\Update-NbtAaPackage.ps1 -Python <codex python>` (now also includes `nbt_a2i_play`), then
  `sh $P/restart.sh`. Plugin changes only take effect after an iDrive restart.
- After **every** service restart the phone must be unplugged and plugged in again (ByeBye). Warn the user beforehand.

Paths on the car: `$P=/var/opt/hmi/data/rw/NbtAndroidAutoRT`, `$R=/fs/ram3/nbt-aa-native`,
plugin `/var/opt/hmi/data/rw/Plugins/NbtAndroidAuto`.

## Never

- Read `/dev/io-amp/routing`, `debug`, `diagnosis`, `processing` (`cat`): right after that the shell stopped working and the
  NBT restarted. `ls /dev/io-amp` is harmless.
- Use `NmeCmdLine -a0` or `-n` on the car (see media sound).
- End stock `io-nme` or `HmiMain3D`, copy VM libraries onto the car, repeat the standalone EGL test.

## 1. Media tab without sound (fixed, confirmed stable by the user)

- Cause: Our video player ran with `NmeCmdLine -a0` ("disable audio track"). The switch stays set in the **shared**
  media engine `io-nme`. Already open graphs kept their sound, every newly opened one got
  `OnSignalAudio(DEVICE_DETACHED)` and no longer called `A2I_Client_Open` at all. Radio and telephone do not run through
  `io-nme` and were therefore not affected.
- Fix: removed `-a0` from `src/android_auto/nbt_decode_runner.c`.
- Side effect: Our video graph now registers `NmeDeviceA2I -> input_stereo_0` with an audio renderer. No proven
  damage so far. If the video suffers because of it: `-ad NmeDeviceNullAudio` would be a candidate (untested).

## 2. Android Auto music through the speakers (works, confirmed by the user: clean)

Chain: phone offers media sink channel 9 (`NBT_SDR_DROP=2,4`) → PCM 48 kHz stereo → queue + own
write thread in `oneplus_native` (`audio_frame`, `audio_writer` in `aa_video_capture.cpp`) → `$R/audio.fifo` →
`nbt_a2i_play` (`src/android_auto/nbt_a2i_play.c`) → `liba2i_client.so` → `/dev/io-amp/input_multich_0`.

Findings:
- All stock sources (DVD, music collection, Bluetooth) play into `input_multich_0`. `input_stereo_0` accepts data but is
  never audible.
- The device has **8 channels**. Opened with 2 channels the sound was completely distorted; with 8 (stereo on channel 0 and 1) clean.
  Packet size = 256 frames × channels × 2 bytes, 16 packets, priority 21.
- The router serves only **one** client per input. Therefore `nbt_a2i_play` stops the stock player before opening:
  `mmecli -c /dev/mme/multichannel stop`. Switch off with `$R/sound.nostop`.
- A media source must be active in iDrive (not radio), otherwise the amplifier does not switch the input through.
- The FIFO is smaller than an 8 KB sound packet: never write or wait from the session thread (that slowed the video
  down and ended sessions).
- Configuration: `$P/sound.args` = `input_multich_0 8` (also the compiled-in default). Log: `$R/sound.log`.
- The player can be swapped during operation (`slay` the old one, start the new one in `$R`), without re-plugging the phone.

Open: skip keys (mmecli knows `next`, `prev`, `play_file`), the stock source stays paused after AA music,
navigation announcements (channel 8) still go over Bluetooth, the installer does not contain `nbt_a2i_play`.

## 3. Session drops and decoder

- The stock player ends an HTTP stream that delivers no bytes for a few seconds (`NmeHttp stream inactive`).
  `fifo_http` ends when the player does not read for 2 s.
- In this case `native_service` restarts only the video chain (`restart_video_chain`), first empties the FIFO and
  sends `SIGUSR1` to the session. `oneplus_native` requests a full frame via video focus NATIVE → PROJECTED
  (`AA_RESYNC` lines). The phone demonstrably answers with config + IDR.
- Keep-alive: after 1 s without a picture the writer sends a filler NAL.
- 12.11.: Live queue 384 KB was too tight (14 overflows, 42 decoder restarts in 20 min with navigation). Now 1 MB, and
  the filler NAL also goes out during an overflow resync (`reader_lost` separates the decoder restart case).
  **Installed, not yet driven.**

## 4. iDrive plugin (sluggishness, split screen, "crash")

- iDrive ignores focus event 52 (→ state 20) for the rest of the drive as soon as the page was once left from a middle
  holding level. Event 54 (→ state 13) keeps working.
- New: one focus event per holding level (XML: 52, 55..60, 54 → states 20..13). `Quick` checks 0.7 s after an event from
  the entry page and falls back one level (`maxLevel`). Minimum interval 400 ms, retry 3 s, loop protection 40/min.
- Lock: As long as Android Auto is running, "Restart" and the picture-mode buttons are ignored in the first 4 s after the entry
  page appears (`accidental()`). The "crash" of 11.11. 20:44 was exactly such a mis-press.
- Confirmed by the user after an iDrive restart: "better".
- Build XML = source XML with LF and **without BOM** (PS 5.1 `Set-Content -Encoding utf8` writes a BOM: use .NET
  `WriteAllText`).

## 5. Input delay

- Installed: access unit delimiter (NAL 9) after every picture and three 8 KB filler packets at 30 ms intervals after the last
  picture of a change. Switch off: `touch $P/aud.off` + service restart. User: "somewhat faster".
- **Main lead, open:** The stock player never decoded more than ~23–25 pictures/s, the phone sends 30 when there is movement.
  Presumably it clocks the stream without timestamps at its own pace, the backlog grows with a moving map. Ideas: rewrite the SPS
  VUI timing to 60 fps before the decoder gets it, or find a Cinemo option for the frame rate.
  `-s 1200` made NmeCmdLine stop after one picture. Hardware decoding was discarded on 10.11.

## 6. Permanent log

- `$P/journal/<YYYYMMDD-HHMMSS>/`: one folder per service run, the newest 60 are kept. `$P/logs` is the current set,
  updated every minute and on state change. `logs.prev` no longer exists.
- `$P/sessions.log`: reason for every session and decoder end.
- All in one request: `scripts\car-journal-collect.sh` (optionally `sh -s <number of runs>`).
- Read first: `AA_LIVE_QUEUE dropped=… drop_runs=…`, `AA_RESYNC`, `decoder ended`, in the plugin log
  `hold event ignored -> next level`.

## 7. Short restarts every 1–5 minutes (evening 12.11., cause found, fix built)

Finding from `sessions.log` (drive 14:54–16:52 and 16:53–17:13): The music ran through, but the **video chain** (fifo_http,
NmeCmdLine, nbt_hwvideo) was restarted about 50 times; each time video focus NATIVE → PROJECTED (picture gone, arrows in the
cluster new). With navigation running, the abort came in a **fixed cycle of 64–66 s** (17:07:40, 17:08:46, 17:09:52,
17:10:56, 17:12:01; 16:24:02, 16:25:07, 16:26:12), otherwise after 3–14 min.

Cause:
- The phone's SPS (baseline, level 3.1) has a VUI **without timing_info**, the stream has no timestamps. The
  stock player therefore clocks it with its own assumed frame rate (never more than ~23–25 pictures/s seen).
  With a moving map the phone sends 30/s. The excess collects in the player's input buffer (the picture keeps
  lagging further behind, the known input delay). When the buffer is full, the player stops reading, fifo_http
  gives up after 2 s, the chain is restarted. Constant excess + fixed buffer = fixed cycle.
- `NmeHttp stream inactive` only means "HTTP stream ended", not a timeout (it also appears on connection errors).
- Second error in `native_service`: The restart counter was only reset if a chain ran for 120 s. With a 65 s
  cycle never, so the fifth restart ended the whole session (16:52:39 after 2 h, 17:13:08 after 20 min), then
  "Invalid channel" and re-plugging.

Fix (built 12.11. evening, `build/aa-entry-20261106/oneplus_native` + `native_service`, old states in `prev-20261112/`;
**installed 12.11. 17:50 UTC, service restarted, not yet driven**):
- `src/android_auto/h264_sps_timing.hpp`: writes timing_info (num_units_in_tick 1, time_scale 120,
  fixed_frame_rate 1 = 60 fps) into the SPS of the codec config, the rest bit-exact the same. Tested in the VM with
  `build/aa-phone-capture-02/phone.h264` (29 → 38 bytes, a second pass changes nothing, Python parser reads 60 fps).
  Whether Cinemo uses the VUI frame rate is **not yet confirmed in the car**. `NBT_AA_SPS_FPS` (default 60, 0 = off);
  switch off on the car: `touch $P/sps.off` + service restart. Capture log: `AA_SPS timing info added`.
- `native_service`: counter reset already after 30 s of runtime; only five aborts in a row with < 30 s each end the session.
- New diagnostic lines in the capture log: `AA_LIVE_BLOCKED <ms>` (player did not read) and `AA_LIVE_OVERFLOW`.
  If restarts keep coming after the fix and `AA_LIVE_BLOCKED` precedes them, the player is still reading too slowly.
  The next stage would then be to couple video acks to the phone's pace (ack only after writing to the FIFO,
  limited to N/s; the infrastructure for this already exists for audio in `acks_`, `aa_session.cpp` in the VM).

### 7b. SPS patch was wrong, now fps limit via video acks (12.11. ~18:00 UTC installed)

- With 60 fps in the SPS the player permanently held **3.9 MB** in its video queue (`NmeGraph video 3.9 MB queue` in
  sloginfo) = ~10 s delay. So it uses the VUI frame rate for clocking with a large pre-buffer. The SPS patch is now
  OFF by default (`NBT_AA_SPS_FPS` default 0), `$P/sps.off` is additionally on the car.
- New: **paced video acks** in the session library (`aa_session.cpp/.hpp`, copy and original in
  `patches/session-video-pacing-20261112/`, in the VM `reference/src/*.orig-20261112`,
  `libnbt_aa_core.a.orig-20261112`). Channel 6 pictures are acked at most `NBT_AA_VIDEO_FPS` per second, the
  setup reply allows only `NBT_AA_VIDEO_WINDOW` (default 3) unacked pictures. The phone therefore cannot send faster
  than the player shows. `native_service` sets 20 fps; file `$P/video.fps` with a different number (0 = no limit).
  Capture log: `[AASession] video paced: at most 20 frames/s acked, window 3`.
- Built with `/tmp/rec/pace/build-pace.sh` (library new, then `b.sh`). Protocol simulator passes, but does not cover
  video. **Not yet confirmed on the car.** Previous programs: `build/aa-entry-20261106/prev-20261112-sps/`
  (with SPS patch) and `prev-20261112/` (state before this evening).
- Check after the drive: sloginfo `NmeGraph video ... queue` (should stay small), `decoder ended` in sessions.log,
  `AA_LIVE_BLOCKED`.

### 7c. Result with fps limit (drive 12.11. 18:05–18:36 UTC) and handover

User: "is ok". From the logs:
- The session ran 1881 s and ended regularly (phone disconnected, "Phone closed socket").
- Only **3 restarts of the video chain** in 31 min: 18:05:58 (34 s after the start), 18:27:58, 18:29:02. Between 18:06 and
  18:27 the picture ran **22 min without interruption**. Before that it was ~13 in 20 min, with navigation every 65 s.
- No more `NmeGraph video ... queue` with a large fill level (the 3.9 MB from the SPS attempt are gone).
- Before **every** abort: `AA_LIVE_BLOCKED 2002 ms, then the reader went away`. The player did not read for 2 s,
  fifo_http gave up after its 2 s (`send_all` in `nbt_fifo_http.c`), after that `NmeHttp stream inactive`.
  18:27:58 → 18:29:02 is again exactly 64 s: so in some phases the player is still full even at 20 fps.
- The line `[AASession] video paced: ...` is not visible in the retrieved logs: The capture log is in
  `/fs/ram3` and was gone after switching off. That the limit was active follows only from the code (native_service sets
  `NBT_AA_VIDEO_FPS=20`, no `video.fps` file). Next time secure the capture log during the drive.

Open approaches, in this order:
1. **fifo_http less impatient**: With a limited rate no permanent backlog can build up any more, a short
   read stop of the player probably recovers. The 2 s abort in `send_all` forces the restart. Candidate: 6–8 s
   (constant in `nbt_fifo_http.c`). Side effect: with a really dead player detection takes longer.
2. Fine-tune the limit: `$P/video.fps` e.g. 15 or 18 and/or `NBT_AA_VIDEO_WINDOW` 2. The limit counts pictures,
   not bytes: large pictures with fast map movement can still overtake the software decoder.
3. Measure instead of guessing: periodically log the rate and bytes per second that really go into the FIFO
   (`live_writer`), plus `sloginfo | grep 'NmeGraph video'` during the drive.
4. The abort 34 s after the start occurs more often (also earlier, e.g. 16:53:26 after 9 s): look at the start-up phase
   separately.

**Repair log backup (before the next test drive, user's wish):** The raw logs are in `/fs/ram3` (RAM, gone
after switching off); `scripts/nbt-aa-boot.sh` (loop lines ~95–131) backs up an excerpt every minute to
`$P/logs`, at the next start into the journal. Three gaps prevented the evaluation today:
1. Line ~118: only the **newest** `capture-*.log` is backed up. After a long session the short
   failed attempts after it (`capture-2..4`) overwrite the excerpt of the drive (that is how `[AASession] video paced` was lost).
   → Back up every `capture-N.log` of the run as its own `$L/capture-N.log` (same grep filter), only if it has
   changed (`cmp`).
2. Line ~120: only `tail -800`. → Significantly more (e.g. 5000 lines), the filters keep it small.
3. Line ~125: `NmeGraph video` is filtered out, and sloginfo is only backed up on a state change. The
   fill level of the player queue (most important measurement for delay and restarts) is thus never stored permanently.
   → Once per minute append `sloginfo | grep 'NmeGraph video' | tail -1` with the time to `$L/nme-queue.txt`.
Flash load: a few KB per minute. Deploying: `boot.sh` via `scripts/Update-NbtAaPackage.ps1` (also uploads
`boot.sh`/`restart.sh`), takes effect from the next service start; without a connected phone no re-plugging is needed.
`scripts/car-journal-collect.sh` must also output the new files (`capture-*.log`, `nme-queue.txt`).

**Logs of this evening locally** (not in Git, `.local/` is ignored): `.local/car-logs/20261112-evening/`
- `state-after-pacing.txt`: state after the drive with fps limit, end of sessions.log, io-nme log
- `journal.txt`: journal of the last 8 service runs (`scripts/car-journal-collect.sh`)
- `sessions-full.log`: `sessions.log.1` + `sessions.log` complete (all aborts of the day)
- `journal-1738-before-fix.txt`: journal before all changes of the evening (65 s cycle)
- `sps60-10s-delay-1758.txt`: evidence for the SPS failure (`NmeGraph video 3.9 MB queue`)
- `snapshot-restart-12171433.txt`, `snapshot-restart-12180132-sps60-session.txt`: restart snapshots
- `sps.py` (SPS parser), `test_sps.cpp` (VM test of the SPS patch)

**State of the sources**: `src/android_auto/aa_video_capture.cpp`, `nbt_native_service.c`, new `h264_sps_timing.hpp`;
session library in `patches/session-video-pacing-20261112/` (changed + `.orig`). None of this is committed.
Installer payload and exe contain none of this evening's changes.

## 8. Flow control, patient fifo_http, track info and media keys (12.11. late, built, NOT installed)

Evaluation of the logs and the Cinemo libraries (`.local/aa-decoder-runtime/`), without the car:

- **Every** restart of the video chain began with the 2 s abort in `fifo_http` (`send_all`). The player kept running meanwhile
  and worked off its queue (snapshot 17:13:01–08: 0.6 MB, falling). So it would have kept running.
- The settings of the stock configuration `/opt/mm/etc/io-media-cinemo.cfg` apply **also to our player**
  (options are global in `io-nme`). Evidence: `InitConnection(0) -> CinemoErrorTimeout` exactly 5.0 s after connecting,
  `Delay retry for 3000 ms`. Important: `http-waiting-for-data-timeout = 5000` (5 s without data → player disconnects and
  reconnects), `http-retry-delay = 3000`, `http-low-level-retries = 3`, `http-cache-size = 1024`. The old
  `fifo_http` accepted only **one** connection, the reconnect ended with `Couldn't connect to server`.
- Default values of the engine (read from `NmeOptions::ResetOptions` in `libNmeBaseClasses.so`): `General/Buffer/Stream`
  4096 KB (= the 3.9 MB from the SPS attempt), `StreamPrefetch` 1024 KB, `FileCache` 1024 KB, `Video/FrameDropThreshold`
  50 ms, `Video/MaxRenderedFPS` 0 (no limit, unless the stock configuration sets something else: the rear part
  of the cfg is not available locally). Options could be set via `cinemo_options.xml`, but then also act on
  the stock player (like `-a0` back then): only after asking.
- With 60 fps in the SPS the queue stayed full, although the player would then have had to clock faster: the ~25 pictures/s
  are a throughput limit (decoding + displaying), not a clock. The fps limit (20) therefore stays.
- `io-nme` can only be started in the VM as root (`resmgr_attach`). For experiments with the real engine the
  user has to start a command as root in the VM console (model `/tmp/nbtcinemo`).

Changed (sources in `src/android_auto/`, library in `patches/session-video-pacing-20261112/`, there also
`build-flow.sh` for the VM; programs in `build/aa-entry-20261106/`, previous state in `prev-20261112-pacing/`):

- **Flow control** (`AASession::setVideoAckGate`, `postVideoConsumed`): A picture is only acked to the phone once
  the writer has written it to the FIFO (or discarded it), in addition to the fps limit. The phone is never more than 3
  pictures ahead; a player that briefly does not read stops the phone video instead of filling the queue and forcing a
  key frame. Safety net: after 15 s without feedback it is acked anyway. Off:
  `touch $P/video.gate.off`. Capture log: `[AASession] video gated: ...`.
- **`fifo_http` new**: waits 10 s for a player that does not read (`$P/http.stall` in ms), stays open for reconnects
  (a new connection starts only with the config, file `http.resync` → service sends `SIGUSR1`), `TCP_NODELAY`
  (a picture goes out in several pieces below segment size; Nagle + delayed ACK is a candidate for the
  remaining ~0.5 s), own log `$R/http.log`. VM test `src/android_auto/test_fifo_http.c`: new passes, the old
  `fifo_http` fails at a 4 s read pause and at reconnect.
- **Track info**: channel 12 → `$R/media.state` (state, position, duration, source, title, artist, album, track, cover)
  and `$R/media.cover` (image file from the phone). Capture log: `[MEDIA] ...`. Nobody displays it yet.
- **Media keys**: 85/87/88/126/127 are registered with the phone (`NBT_SDR_MEDIA_KEYS=1`, off with
  `$P/mediakeys.off`) and accepted via `input.fifo`. Test in the car: `echo 'K 87 1' > $R/input.fifo; echo 'K 87 0' > $R/input.fifo`.
- **Steering wheel**: `nbt_knob` logs every change in FBlock 0x15 (`[Wheel] 15/02 fkt=... :`), backed up as
  `wheel.txt` in the journal. Assignment without a rebuild via `$P/mfl.map` (`<fkt hex> <value hex> <key>`, e.g. `514 01 87`).
  Known so far only fkt 401 (periodic) and 513 (MODE).
- **Log backup** (`scripts/nbt-aa-boot.sh`): each `capture-N.log` individually (5000 lines), `http.log`, `wheel.txt`,
  once per minute the player queue level in `nme-queue.txt`. `scripts/car-journal-collect.sh` outputs them.
- `scripts/Update-NbtAaPackage.ps1` now also deploys `fifo_http`. New: `scripts/car-media-probe.sh` (read only:
  complete Cinemo configuration, mme/mcd, mmecli help, steering wheel keys, `http.log`).

**Installed on 13.11.2026 21:46 UTC** (`native_service`, `oneplus_native`, `fifo_http`, `nbt_knob`, `boot.sh`; service
restarted without a connected phone, running; previous files on the car in `$P/prev-20261112/`). Requests of this day in
`.local/car-logs/20261113/`: `journal.txt` (no session since the evening of 12.11.) and `media-probe.txt`. From them:
- Complete Cinemo configuration: `video-max-rendered-fps = 0`, `buffer-stream-kb = 4096`,
  `buffer-stream-prefetch-kb = 1024`, `thread-prio-playback = 10`, `thread-prio-video-device = 14`. So there is no
  configured frame rate limit; the ~25 pictures/s are throughput.
- Media management: `mme-becker -c /opt/mm/etc/mme.conf`, `mcd -L /etc/mcd.cfg`, `qdb` (database `mme`),
  `io-media-cinemo`, `io-media-generic`. The iPhone is attached as `io-fs-media -dipod,...,transport=ser:...dev=/dev/IAP1,
  mount=/fs/bti...` (iAP over a serial device). `mmecli` without `-c` finds no `/dev/mme/default`; contexts are
  `multichannel`, `zone1..4`, `zoneVN`. Not yet read: `/etc/mcd.cfg`, `/opt/mm/etc/mme.conf`.
- Steering wheel capture is running (`[Wheel] 15/02 fkt=401`), skip keys have not been pressed yet.

**Confirmed with the phone while stationary (13.11. 21:49 UTC):** Session starts with flow control + fps limit
(`video paced` and `video gated` in the capture log), `[SDR] ... media keys 85 87 88 126 127 declared` is accepted by the phone,
`media.state`/`media.cover` arrive (Spotify, title, artist, album, duration, cover 50–84 KB). Keys via
`input.fifo`: 85 toggles pause/play, 87 skips forward, 88 twice skips back (once = start of the track).
`http.log` shows only `player connected`. Still open: drive with navigation (restarts, delay), steering wheel keys.

**Skip keys found (13.11. 21:52 UTC):** Skip key on the radio control panel = `15/0C fkt=C07` (02 pressed, 00 released;
01 presumably the other direction, not yet seen), thumbwheel on the steering wheel = `15/02 fkt=C30` (80 at rest, 81 or
7c–7e when turning). Both go to the stock source: The music collection opens its next track and then hangs for 10 s
on `input_multich_0` (`A2I_Client_GetNotification() TimeOut`), because `nbt_a2i_play` holds the input.
`nbt_knob` can now do comparisons (`>80`, `<80`), triggers once per actuation, accepts skip only if Android Auto
is playing (`media.state` state=2), 1 s afterwards stops the stock source again (`mmecli ... stop`) and rereads `mfl.map`
on change. The assignment `config/mfl.map` is on the car (`C07 02 87`, `C07 01 88`, `C30 >80 87`, `C30 <80 88`).
`nbt_knob` was swapped during operation (started by hand, `boot.sh` clears it away at the next start).
**User 13.11. ~21:57 UTC:** The keys on the radio work. The thumbwheel on the steering wheel must **not** be intercepted:
There is only this one wheel on the steering wheel, it scrolls the track list in the cluster, and skipping is done through it as soon as
the system knows the track with track info. The two `C30` lines were removed from `mfl.map` (car and
`config/mfl.map`). So skipping on the steering wheel only works via the route "Android Auto as a real media source with track info".

Not tested: everything with phone and player (flow control, reconnect at the real Cinemo, track info, media keys). The
protocol simulation passes, but does not cover video.

Next steps at the car: deploy, `sh $P/restart.sh` (re-plug the phone), drive with navigation and music, pressing
skip keys on the steering wheel meanwhile; afterwards `car-journal-collect.sh` and `car-media-probe.sh` in one request each. Read:
`http.log` (read pauses in ms, reconnects), `nme-queue.txt`, `decoder ended`, `[MEDIA]`, `[Wheel]`.
For "Android Auto as a real media source" (track in the cluster like with the iPhone, cover, skip via the stock source) the
investigation of mme/mcd on the car is still missing; ideas: virtual data carrier with three tracks (previous/current/next) via
its own resource manager, or cluster texts directly via `nbt_cluster`.

## 9. Android Auto as a stock media source (13.11. late, first proof)

Wish of the user (highest priority): track with track info in the cluster, skip via the one thumbwheel on the steering wheel (via the
track list in the cluster), if possible with cover, "like an iPhone on USB".

Findings (`.local/car-logs/20261113/mme-probe.txt`, `qdb-probe.txt`):
- `/etc/mcd.cfg` reports every **mount** under `/fs/usb*` as an inserted data carrier (`PATH_MEDIA_PROCMGR`). A
  procmgr symlink (`ln -sP`) is not enough.
- Database `mme` (`qdbc -d mme "<sql>"`): slots 1–10 = "USB" under `/fs/usb0`–`/fs/usb9`; tables `mediastores`,
  `library`, `folders`, `trksessions` etc. `wav` and `flac` are registered as audio in `mme.conf`.
- `/opt/share/bin/io-fs-media` can neither be started nor copied from the root shell (Permission denied).

Proof 22:07 UTC: `src/android_auto/nbt_aa_usb.c` (own resource manager, mirrors a source directory read-only)
mounted under `/fs/usb0` → mcd recognizes it, `mme-becker` creates media store 46 in slot 1 ("USB", MSS `devb`),
`NBTMediaMainApp` opens it. Not yet synchronized and not yet confirmed by the user in iDrive. Test files on the
car (RAM, gone after ignition off): `/fs/ram3/aausb/AndroidAuto/01-Testton-FLAC.flac`, `02-Testton-WAV.wav`, program in
`/fs/ram3/aatool/`. End: `slay -s TERM nbt_aa_usb`.

Further the same evening (22:10–22:14 UTC, requests `usb-check*.txt`, `usb-play*.txt`, `mmecli-strings.txt`):
- User: no USB device is visible in iDrive. mme does not synchronize on its own, the HMI does not list the data carrier
  (no real USB device behind it). `nbt_aa_usb` now answers `DCMD_FSYS_MOUNTED_AT/ON/BY`, `OPTIONS`,
  `LABEL` ("Android Auto" becomes the name of the media store) and `DCMD_CAM_DEV_SERIAL_NUMBER`.
- With `mmecli -c /dev/mme/multichannel` everything needed works by hand: `resync_mediastore <msid> 7` reads the files into
  `library` (FLAC: title, artist, duration from the tags; WAV: duration only), `newtrksession l "<select fid ...>"`,
  `settrksession <id>`, `play` → the stock player plays FLAC and WAV from `/fs/usb0` gaplessly into the amplifier
  (end `nbt_a2i_play` beforehand, it holds the input). Further commands in the program: `metadata_set`,
  `metadata_set_xml`, `sync_file`, `trksession_append_fids`, `play_file`, `next`, `prev`, `start_device_detection`.
- Do not repeat: `settrksession` without an argument sets session 0 (deleted the HMI's running session).
- Open: Did the user hear the tones, and what did iDrive and the cluster show while mme played our session?

22:17–22:28 UTC: The user heard both test tones and saw title/artist in iDrive (in the music collection)
while mme played our session. After that a live version was built and started by hand (RAM only):
- `src/android_auto/nbt_aa_usb.c` v2: `/fs/usb0/01.flac` "Vorheriger Titel", `02.flac` current song (tags and cover
  from `media.state`/`media.cover`), `03.flac` "Naechster Titel"; all three deliver the live sound from `audio.fifo` as
  endless FLAC from uncompressed frames; `$R/usb.state` for the script.
  Start: `slay nbt_a2i_play`, then `nbt_aa_usb --mount /fs/usb0 --dir $R --log <file>`.
- `scripts/nbt-aa-usb-ctl.sh` (on the car `/fs/ram3/aatool/ctl.sh`, runs as long as `ctl.run` exists, log `ctl.log`):
  resync → new track session → `play <fid of 02>`; if 01/03 is read for longer than 250 KB in one go, the Back/Next
  key goes to the phone; new tags (song change) → start over.
- First run 22:27: medium 48, session 3719, the stock player plays `/fs/usb0/02.flac` "Promi Party" live in
  real time, 1 s lead until the sound. Not yet confirmed by the user: sound quality, title/cover in iDrive and cluster, skip via
  the list, behavior at a song change.
- Not yet integrated: `native_service` still starts `nbt_a2i_play`; none of this is in `$P`.

Plan (original): Track files whose content is the live sound of Android Auto (the stock player plays, which removes
`nbt_a2i_play` and the `mmecli stop` trick), tags and cover from `media.state`/`media.cover`, a rolling set of
files in which "next/previous file opened" becomes MEDIA_NEXT/MEDIA_PREVIOUS for the phone. Open: Does the
stock player play WAV and the self-generated FLAC, does the HMI take tags/cover from the file or only from the database, how
is the title updated at a song change. Before live files: own attribute per file (now all share two
attributes, a blocking read would hold up everything else).

## Backups

- `build/aa-entry-20261106/prev-20261112-pacing/` (state with fps limit, before flow control; the old `fifo_http`
  is in `installer/payload`)
- `build/aa-entry-20261106/prev-20261111/` (programs before 11.11., plugin .so + .xml before the changeover)
- `build/aa-entry-20261106/prev-before-aud/` (before the end-of-picture marker)

## Next steps

0. **First read sections 7–7c** (restarts of the video chain, fps limit, open approaches, log storage).
1. Read the journal after the next drive with navigation: count overflows and decoder restarts.
2. Frame rate of the player (section 5).
3. Skip keys and restart of the stock source.
4. Bring the installer payload and exe to this state (`nbt_a2i_play`, `sound.args`, journal in "Save logs").
5. Delete `_nbt-dev-parked` on the NBT only after asking.
