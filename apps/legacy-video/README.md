# Legacy video path: notes that do not fit in code comments

The Android Auto picture of the original NBT goes through the stock Cinemo player: a phone H.264 stream is served by
fifo_http, played by NmeCmdLine (started by decode_runner) into a stock video window, and made visible by nbt_hwvideo.

## decode_runner (nbt_decode_runner.c)

decode_runner starts the stock Cinemo command line player NmeCmdLine as its own child and keeps it under control.
NmeCmdLine is only a client of the shared, stock io-nme media service; decode_runner never starts, stops or changes
io-nme itself. It forks, runs NmeCmdLine in its own process group, waits for it and stops it again (SIGTERM, then
SIGKILL after 4 s) when asked to or when the time limit is reached.

Usage: `decode_runner <seconds> <path to NmeCmdLine> <input URL or file> <mode>`

- `seconds`: 0 is no limit, otherwise 1 to 3600.
- `mode`:
  - `screen`: hardware video path. It draws into the stock video window of Cinemo output 1 (the window nbt_hwvideo makes
    visible); the phone content rows 0 to 299 of 480 are stretched to 800x480 (`-vr 0,0,1000,625`, insets 0,180,0,0).
  - `screen720`: the same for a 1280x720 phone canvas (content rows 0 to 479, insets 0,240,0,0, crop 667/1000).
  - `screencenter`: the whole 800x480 canvas 1:1 without crop; nbt_hwvideo centres the window.
  - anything else: no display; the decoded frames go to the raw video file or FIFO given as `<mode>` (the old PNG
    pipeline, option `-n`).

Exit status: 124 when stopped by decode_runner, otherwise the exit status of the player (128 plus the signal if it was
killed); 2 for bad arguments, 125 when the process group setup failed, 127 when NmeCmdLine could not be started.

### io-nme options are global

Disassembly of io-nme 1.24.13 and NmeCmdLine shows that `NMECTL_SET_OPTION` (0x80000501) calls `NmeOptions::SetOption`
on the one global `g_options` of io-nme. Every playback graph reads it when it is built, whichever client created the
graph. NmeCmdLine turns its command line switches into such SET_OPTION calls: `-a0` is `Audio/Enable=0`, `-wd`, `-wi` and
`-wm` are `Video/HardwareDecode`, `Video/HardwareDeinterlace` and `Video/HardwareMix`, `-vd` is `Plugin/VideoDevice`, `-n`
selects the Null audio and video plugins, and so on. The player of iDrive (io-media-cinemo) sets its options once when it
starts.

So `-a0` switched the audio off for every playback that iDrive built afterwards. The source that was playing kept
playing, the next source switch (Bluetooth, AUX and so on) built a graph without audio, and it stayed so until io-nme was
restarted (HMI reboot). Therefore:

- `-a0` is not used (the H.264 stream of the phone has no audio track anyway);
- the options that NmeCmdLine can change are saved before it starts and written back when it ends (`NME_OPTS` in the
  code). The first save of each boot is kept in `nme-options.saved` (boot.sh deletes it), so a decoder that was killed
  hard cannot make a changed value the "original";
- `Audio/Enable` and `Video/Enable` are always written back as 1: iDrive never switches them off, and this also repairs
  an io-nme that an older version had changed.

### Player options

- Software decoding is the default (`-wd 0 -wi 0 -wm 0`). Hardware decoding (`-wd 1`) gives a picture, but the io-nme
  video queue grows to 0.85 MB (seconds of delay; software keeps it at 0.004 MB), and a playback speed above normal
  (`-s 1200`) makes NmeCmdLine stop after the first frame of the live stream. Hardware decoding is opt-in through the
  flag file; it is read at every decoder start, so it applies from the next session on.
- `-vd NmeDeviceScreen -vi <output>` renders into the stock window.
- `-vf` disables frame dropping. The live stream has no usable timestamps; without it the renderer dropped 992 of 1204
  frames and the picture froze.
- `-x`, `-y`, `-xx`, `-yy` set the window to 800x480 at 0,0. With only `-vr` the window took the cropped size 800x300:
  the lower part was black and the picture squashed.
- `-vr` crops the source in 1/1000 of its size, `-va 3` stretches the crop to the window.
- `-i -ic` adds timing information.
- The stop sequence allows 4 s for a clean tear-down of the graph of the client inside the shared io-nme. After abrupt
  session ends the next session showed no picture until a reboot, probably because of a leftover graph or window.

## fifo_http (nbt_fifo_http.c)

fifo_http is a single-client loopback HTTP server that streams H.264 from a FIFO. The stock Cinemo player cannot read a
FIFO directly, but it can play an HTTP URL. The program waits for exactly one client on `127.0.0.1:18765`, answers its
request with an endless `video/h264` response and copies everything that arrives in the FIFO to that client.

Usage: `fifo_http <h264 fifo> <ready file>`. The ready file must not exist yet; it is created once the client is
connected, so the service knows the player is reading.

Exit codes: 0 for a normal stop, 2 for bad arguments or a setup error, 3 for a client error. Buffering is bounded: data
is read in 64 KiB chunks and a send that cannot make progress for 2 s ends the stream, so back-pressure replaces
unbounded memory.

The FIFO is opened O_RDWR so it stays open while no writer is attached and reads never see EOF between sessions.

## nbt_hwvideo (nbt_hwvideo.cpp)

nbt_hwvideo shows the Android Auto picture through the hardware video path of the original NBT: full screen in front of
iDrive at 23 fps, 27 % CPU and no texture uploads.

The decoder (`NmeCmdLine -vd NmeDeviceScreen` with the stock id, Cinemo output 1) renders into the window
`CinemoVideo1_TaskA` on the Intel side. nbt_hwvideo then does what the video page of the HMI does, plus two things the HMI
does only on its own video page.

1. MOST to VideoApp (the sequence captured from the HMI):

   | message                                      | meaning                                                                   |
   |----------------------------------------------|---------------------------------------------------------------------------|
   | D7/01 060 StartResult {h, 16, 01}            | BuildVideoConnection, source 0x16 to the sink CID                         |
   | D8/01 C05 Set {16 00}                        | CurrentVideoSource                                                        |
   | D8/01 C03 Set {0,0,800,480}                  | VideoViewport                                                             |
   | D8/01 C01 StartResult {h}                    | StartVideo; dev-nvideocapture captures the Intel output (800x480)         |
   | D8/01 C04 Set {0,0,1280,480}                 | ScreenViewPort, giving the WAL window VIDEO (0x41c) 1280x480              |

2. DisplayManager: `CinemoVideo1_TaskA` is made visible with the size 800 x (480*480/rows), so that the phone content
   rows (0 to rows-1) fill the 480 captured lines. With rows=300 that is 800x768, and the GPU scales 800 to 1280, which
   is 1.6 in both directions.
3. WAL: `setVisible(0x41c, 1)` and `setZOrder(0x41c, 1)`. A smaller z is in front; the HMI window 0x100 has 256.

While `/fs/ram3/nbt-aa-hidden` exists (the iDrive page is on screen) the video window is hidden without stopping
anything. On SIGTERM the stop sequence runs: D8 C02 StopVideo, D7 061 RemoveVideoConnection, D8 C05 {00 00}, and
DisplayManager is set invisible.

Usage: `nbt_hwvideo [--rows N]`, where N is the number of content rows of the 800x480 phone canvas (default 300; 480 is
the whole frame). `LD_LIBRARY_PATH=/opt/sys/lib:/lib:/usr/lib` is needed for the DSI and WAL libraries.

Other options: `--viewport x,y,w,h` is the ScreenViewPort on the 1280x480 display (stock values such as 213,0,853,480 for
16:9 DVD; `240,0,800,480` is 1:1). `--registry` prints the VideoApp addresses and exits (read-only), `--registry-all`
prints every FBlock of the registry, `--keep-hmi` keeps iDrive visible beside a narrower viewport, and `--hmi-visible` is
the repair that makes the iDrive HMI window visible again.

### HMI window and narrow viewport

With a narrower viewport (1:1 picture in the middle) the iDrive HMI window (WAL 256) would show left and right of the
picture. It is made invisible while Android Auto is in front, so the sides are black. It is restored on every hide, on
exit, on fatal signals and by `nbt_hwvideo --hmi-visible` (native_service calls it after a session). The HMI is made
visible before the picture goes away.

### VideoApp addresses and start

The device addresses of VideoApp change with every start of iDrive (for example 0x2007 and 0x2008 before a restart and no
answer after it). They are taken from the registry attribute 0xC0000001 of the server: a u32 count, then count entries of
`{u16 address, u16 fblock << 8 | inst}`.

After an unclean session end the picture did not come back until a reboot. The start is therefore repeated: first a
connection that a previous run may have left in VideoApp is cleared (StopVideo and RemoveVideoConnection, harmless when
there is none), then the connection is built and started, and when both ResultAcks do not arrive within 1.5 s it tries
again, up to 3 attempts.

The Cinemo window and the WAL video window appear only when the decoder renders and the capture runs, so the display
settings are applied repeatedly during the first 12 s, and then whenever the Android Auto page appears or disappears. The
window is hidden only when the page has been away for 400 ms, because BACK and the side panels are put right back by the
plugin.

## h264_sps_timing (h264_sps_timing.hpp)

The SPS of the phone (Baseline, level 3.1) has a VUI without timing information and the stream has no timestamps, so the
stock player (Cinemo, raw H.264 over HTTP) plays it at a frame rate it assumes itself: never more than 23 to 25 pictures
per second were seen. While the navigation map moves, the phone sends 30 per second. The surplus piles up in the input
buffer of the player, so the picture runs further and further behind. Once that buffer is full, the player stops reading,
fifo_http gives up after 2 s and the whole video chain is restarted. On a drive with navigation this happened every 64 to
66 s, and after five restarts in a row the service ended the session and the phone had to be replugged.

The fix writes timing_info into the VUI (`num_units_in_tick` 1, `time_scale` 2 x fps, `fixed_frame_rate_flag` 1), so the
player paces at fps pictures per second, which is faster than the phone ever sends, and plays every picture as soon as it
is there. Everything else in the SPS stays bit for bit the same. An SPS that already has timing information, or one that
cannot be parsed (scaling matrices), is left alone.

## accessory_window (accessory_window.c)

The program holds a temporary QNX path-space lease for a controlled phone reconnect, with the resource-manager technique
adapted from NBT-AAD usb_direct.cpp. It modifies no file and makes no USB request, endpoint read or service termination.
The paths it covers are those of aoap-switch, devc-serusb-aoap and `iofs-pfs.so`.

The player library is not io-fs-media itself, because `/opt/conn/bin/io-fs-media_BT` (Bluetooth audio) links to it.
Instead the lease covers its MTP module `iofs-pfs.so`, which only the copy for the phone (`io-fs-media -dpfs`) loads. The
copy for Bluetooth uses `/fs/sda0/opt/conn/lib/iofs-mediabt.so`. Paths that do not exist are skipped.

## Tests

test_fifo_http runs fifo_http in a VM with a stand-in for the player, so no Cinemo is needed. Run it in an empty
directory that contains `./fifo_http`. A feeder thread plays the session: it writes a codec config and then padded
pictures (20 per second) into the FIFO, and writes a new config whenever fifo_http asks for a resync (file `http.resync`),
as native_service and the session do. The main thread plays the player:

1. It reads, then does not read for 4 s, then reads again. The connection must survive.
2. It closes and connects again. The new connection must begin with the codec config.
3. It closes for good. fifo_http must end by itself (reconnect time-out).

test_decoder_deadline is a VM-only supervisor for the copied Cinemo null-renderer experiment; it is never run on the
car. Its signals target only its own unreaped child group. NmeOpen in the original libNme is a client of a resource
manager, so the copied decoder libraries alone cannot run NmeCmdLine in a clean VM; the test checks that prerequisite and
does not open the node.
