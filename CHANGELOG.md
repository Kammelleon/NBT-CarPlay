# Changelog

Versions are named after the build date of the installer payload. Since 2026-12-07 the package version is the
GitHub build's name (`2026.12.07.17-b345a1ff`: UTC date, run number, commit) with `+CLEAN` or `+DIRTY`; iDrive's
Settings > About shows it for each slot.

## Unreleased (NBT-CarPlay, on valinet/nbt-android-auto `fbab094`)

- **CarPlay sound, the high notes:** since the sound moved to source f3 (2026-12-06) the iPhone's 44.1 kHz music was
  converted to 48 kHz and back to 44.1 kHz, both times by linear interpolation: a 15 kHz tone came out 5.5 dB lower
  with almost as much noise beside it (host test `src/carplay/test_audio_rate_host.c`). The mix now runs at the
  output's 44.1 kHz and hands the samples on as they came. Advanced > **Play CarPlay audio without resampling**
  (ticked by default) switches back, from the next session on. Tested on a PC only, not in a car yet.
- **Wired CarPlay, the stages on the page:** worded for the driver ("waiting for the iPhone on USB", "switching the
  iPhone to CarPlay mode", "the iPhone is checking the car", "securing the connection"); "Tap Trust on the iPhone" only
  while the iPhone asks; the stages that lasted 0.1 s or never showed are gone. Wireless as before. Built, not in a
  car yet.
- **Start history:** the start script keeps a history of the last 40 starts (`boot.history`, in the diagnostic zip).
  Tested on a PC only, not in a car yet.
- **What a report says by itself (log keeping only; tested on a PC only, not in a car yet):** a journal of sessions
  on flash (`sessions.log`: every session's start and end, the program's exit status, and for CarPlay how far the
  connection came and why it ended: `result=` and `phase=`, from the last line of `nbt_carplay`'s log; its exit
  status is unchanged), a line when a connection stays in one step for 30 s, the time in front of every `knob.log` line, the unit's
  fingerprint once per start (`logs/fingerprint.txt`), and in the installer's zip a `summary.txt` and a filter that
  takes addresses, the phone's and the Wi-Fi network's name, dialled numbers, pairing identifiers and serial numbers
  out (`privacy.txt` says what was changed). No log grows
  without a limit any more: logs in RAM are cut at 128 KB, old session logs are deleted, a repeating log line is
  limited, and the copies to flash are limited to 30 in 5 minutes. See [docs/DIAGNOSTICS.md](docs/DIAGNOSTICS.md).
- **CarPlay, iDrive controller:** a tilt of the controller is sent to the iPhone as a full deflection held for 80 ms
  (it was sent as 1 of 127, inside the range the iPhone ignores). Not car-tested.
- **Fixes found by reading the code (tested on a PC only):** two bounds in the screen stream's frame conversion and
  one in AirPlay's pair-verify (a buffer of 200 bytes for up to 284); `nbt_decoder`'s "show the last picture again"
  timer waits on the time since start instead of the calendar clock, which the car sets while running.
- **Reverse:** the CarPlay picture goes as soon as reverse is engaged or the parking assistant comes on, not about
  half a second later, which could reset the head unit from the second reverse of a boot on (see
  [docs/DECODER.md](docs/DECODER.md)).
- **Diagnostics:** the ends of the newest `carplay-N.log` and `nbt_decoder-N.log` and the decoder's arguments are kept
  on flash with the other logs, and a change of the parking assistant's state triggers a copy too (before, none of
  them survived a reset).
- **Plugin log:** an entry longer than the line buffer no longer makes `write()` read past it.
- **More diagnostics (log only):** the certificate's checksum and read time, the reasons behind ending the car's iPod
  handlers, long writes into the decoder's FIFO, who ended the screen stream, each session's length, what every
  parking assistant status met, and iDrive's current screen (`hmi.graphicalContext`, one more subscription;
  `ctx-log.off` leaves it out). The logs are also copied when reverse gear or the hidden picture changes, and with
  `logs.fast` every 5 s for a minute after a change and once a minute during a session. See
  [docs/DIAGNOSTICS.md](docs/DIAGNOSTICS.md).
- **valinet/nbt-android-auto merged up to `8b619f4` (2026-12-09):** slots A / B with the loader, the settings pages,
  the Online Entertainment row, audio gain, persistent session logs, the installer's safety net and everything else
  of its changelog below. Where both had the same thing, valinet's stayed: his USB stick (`disable_aacp.txt`, read by
  the loader) instead of this fork's `NBTAAOFF` stick, his **Reboot head unit** instead of **Restart NBT**; the
  install in steps, "Watch after restart" and "Emergency: switch package off" are gone with the menu entry they were
  built around. Built with the open toolchain (nbt_carplay, nbt_decoder) and tested on a PC only, not in a car.
- **JayJay3071's nbt-android-auto 2026.12.08 merged**
  ([JayJay3071/nbt-android-auto](https://github.com/JayJay3071/nbt-android-auto), its changelog has the details):
  - from its installer, on top of valinet's slot installer and with this fork's confirmation page: the refusal to
    write on top of its package of 2026.11.28 or older, *Install / Update* resets the restart guard, *Credits /
    licenses* shows who wrote what (its **Restart NBT** gave way to valinet's **Reboot head unit**);
  - the start script's restart guard: after three starts of the head unit in a row that each ended within three
    minutes of the service's start, the next start goes without the service;
  - CarPlay navigation in the instrument cluster with roundabout exits and lanes; the radio panel's skip keys; the
    call screen again on a turn of the roller;
  - its earlier sound path and experiments, in source only (not built or installed).

  The licenses are described in [LICENSE.md](LICENSE.md) and [NOTICE.md](NOTICE.md); Valentin Radu's permission for
  JayJay3071's binary releases does not apply to this fork.

## Unreleased (fork valinet/nbt-android-auto)

- **Installer:** every command is checked before it is sent: nothing outside the two installed folders, no `.` / `..`,
  no wildcards; `--dry-run` prints what would change without changing it. The slot cleanup no longer takes `.` and `..`
  for files (it removed the slot it had just written). What the code can change on the car: docs/CAR-SAFETY.md.
- **Logging (Advanced):** "Enable persistent logging" (off by default, after a reboot) keeps the session logs on the
  head unit's storage, up to 20 MB, so they survive a crash or a restart; the page shows the sessions logged, the
  space they take and the storage's size. Every log now starts with the version that wrote it, and CarPlay's logs are
  copied to storage like Android Auto's. Advanced: Logging is the last row before the checkboxes. Not car-tested yet.
- **Reboot:** talks to the head unit's own diagnostic server; no gateway address to store or search for any more
  (the installer's Gateway field and Search button are gone). Not car-tested yet.
- **Decoder mode (default):** the picture decoded with FFmpeg and shown through the car's own video path; no more lag
  when the USB sound runs, up to 60 pictures/s. Used whenever `nbt_decoder` is installed (`decoder.off` = the old path); see
  [docs/DECODER.md](docs/DECODER.md).
- **Parking assistant:** while it is on, Android Auto stays out of the way; when it closes, Android Auto comes back
  (NAV), also right after boot before the controller has been touched.
- **Decoder:** each picture is shown as soon as it has arrived, not when the next one comes (the knob reacted late in
  apps that send few pictures, such as YouTube Music).
- **Car microphone:** Google Assistant and voice search hear the car's microphone (endpoint `/output_multich_0`,
  converted to 16 kHz mono); `NBT_MIC=0` turns it off. A long press of the steering-wheel voice button starts the
  Assistant while Android Auto is on screen; a short press stays with BMW's voice control. While the Assistant
  listens and answers, another playing source (radio, Bluetooth) is muted and the answer plays in its place; BMW's voice control pauses Android Auto music and
  plays it again afterwards.
- **Calls:** a call made or answered in iDrive pauses Android Auto music; it plays again when the call ends
  (`NBT_CALL_PAUSE=0` off). iDrive's call screen, which took the screen from Android Auto, is sent back.
- **Session:** 15 s without data from the phone before a session counts as dead (was 5 s), so a short stall freezes
  the picture instead of disconnecting; pauses are logged (`AA_USB_PAUSE`).
- **Video flow control:** the phone sends video only as fast as the decoder takes it.
- **USB sound:** three 4096-byte packages queued, writer threads at a higher priority.

## 2026.11.17 (fork valinet/nbt-android-auto)

Tested on a BMW F30 with NBT. Technical details: [docs/FORK-CHANGES.md](docs/FORK-CHANGES.md).

- **Bluetooth / AUX audio fixed:** after Android Auto had run, other sources no longer stay silent until an HMI reboot
  (the decoder switched off io-nme's audio for everyone).
- **Audio source:** the phone starting playback switches the car to Android Auto's source; leaving it pauses the
  phone, returning resumes it. (With the cable setup the source is AUX, and choosing AUX brings Android Auto to the
  front.)
- **Steering wheel:** roller = next / previous, push = play / pause, only on Android Auto's source; no song skip at boot; the roller stays
  with iDrive's contact list for 4 s after the phone button.
- **Controller:** BACK and tilt left / right stay in Android Auto, also with split screen on; NAV brings Android Auto to
  the front; NAV pressed again in Android Auto switches to the phone's audio (AUX) or play / pauses it. These act only
  while a session runs.
- **Start at boot** button (on / off); the service starts right away instead of after 15 s.
- **Parking assistant:** Android Auto comes back when it closes.
- **Night mode:** Android Auto (Google Maps, Waze) goes dark when the headlights are on.
- **Android Auto sound over USB:** music, prompts and system sounds play through the car as their own source (no
  cable); NAV in Android Auto switches to it. The cable setup stays available (`media-jack`).
- **Restart system** button and `scripts/nbt_reset.py` (reboot from a laptop).
- One hold screen instead of 8; USB reads wait 8 s instead of 2 s; Bluetooth audio keeps working while Android Auto
  runs.
- Docs: [docs/WORKFLOW.md](docs/WORKFLOW.md) (commands), [docs/SSH-ACCESS-SERIAL.md](docs/SSH-ACCESS-SERIAL.md) (free
  SSH unlock over the debug serial port).

## 2026.11.10.2

Tested on the car (BMW F07 2014, OnePlus 7 Pro), including install with the installer.

- **Fewer drop-outs:** picking the "exit" icon in the Android Auto rail no longer ends the session ("connected but
  nothing works"); the projection is handed back to the phone after half a second.
- **Clean session end:** before stopping, the service now says goodbye to the phone (ByeBye). After a service restart
  the phone no longer stays stuck until Android Auto is force-stopped.
- **No false "replug the phone":** a session that ran for at least a minute no longer counts as a failed attempt.
- **More reliable menu entry:** the plugin sends at most one hold command per second (two commands 50 ms apart in the
  middle of an iDrive page animation were ignored).
- **Cluster:** smoother road shields and digits (anti-aliased), distances like "5.4" show correctly (the cluster font
  has no comma), the distance bar appears only below 1 km.
- **Diagnostics:** the restart snapshot now includes the session, decoder and video logs of the current boot.
- Fix: updating `nbt_cluster` while it was running failed ("Resource busy").
- Investigated and documented, not shipped: hardware decoding (`-wd 1`, more delay) and a map picture in the cluster
  (the 6WB cluster shows bitmaps only in the top line), see `docs/CLUSTER-HUDTERMINAL.md`.

## 2026.11.09

First release candidate: wired Android Auto with hardware video, iDrive controller, menu entry with autostart, cluster
turn-by-turn guidance, installer for Windows and Python.
