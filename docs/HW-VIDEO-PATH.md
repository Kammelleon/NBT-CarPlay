# Hardware video path without the stick (status 7.11.2026)

## Why
The WAL sprite path (uploading the image as a texture) is not viable for continuous operation. Evidence:
- 7.11., three runs:
  - Run 1: about 60 s, then session end.
  - Run 2: 800x300 at ~9 fps, restart after ~30 s.
  - Run 3: 640x240 at ≤6 fps, restart after ~40 s.
- Runs 2 and 3 each ended with `NVRM: PUSHER RESERVED CMD ERROR / Fifo: Parse Error` in the NVIDIA driver, right after
  `create sprite 31281`. After that came SIGSTOP to all GPU processes, the watchdog, and a restart.
  Evidence: `build/aa-entry-20261106/dump-run2/`, `dump-run3/`.
- In run 3 the driver did not show up in the CPU measurement. So the cause is not load: repeatedly replacing a large
  texture triggers the error sooner or later.
- In addition, the raw-image pipes cost ~28 % CPU (`pipe`), and the software decoder (io-nme) ~24 %.

## How the HMI switches on a video (MOST capture 7.11., phone MTP video)
Capture: `build/video-trace-20261107/trace.log`, recorded with `nbt_knob --trace` (listen only).
The timestamps match the system log (`slog-video.txt`: nvideocapture start 00:13:01 = t≈781, stop 00:13:33 = t≈813).

Participants:

| Address | Role |
|---|---|
| 2021 | HMI |
| 2008 | `VideoApp` with FBlock **D7** (VideoConnectionMaster) |
| 2007 | `VideoApp` with FBlock **D8** (VideoSink CID) |
| 2006 | FBlock 07/11, notified by VideoApp |

Start (observed twice, identical, at t=738 and t=781):
```
2021->2008 D7/01 fkt=060 op=6 (StartResult)  03 aa 16 01     BuildVideoConnection(handle 0x03aa, source 0x16, sink 0x01)
2008->2006 07/11 fkt=D62 op=0  06 00 00 00 00 00 00 nn        (VideoApp internal)
2008->all D7/01 fkt=062 op=C  00 00 16 00 00 00 00           connection table: sink CID <- source 0x16
2008->2021 D7/01 fkt=060 op=D (ResultAck)  03 aa 16 01
2021->2007 D8/01 fkt=C05 op=0 (Set)  16 00                    CurrentVideoSource = 0x16
2021->2007 D8/01 fkt=C03 op=0 (Set)  00 00 00 00 07 80 04 38  VideoViewport (source area) 0,0,1920,1080 -> DisplayManager Src-size
2021->2007 D8/01 fkt=C01 op=6 (StartResult)  03 aa           StartVideo -> dev-nvideocapture starts (800x480, 60 Hz)
2007->2021 D8/01 fkt=301..304 op=C                            brightness/contrast/color/tint
2007->2021 D8/01 fkt=C01 op=D  03 aa                          ResultAck
2021->2007 D8/01 fkt=C04 op=0 (Set)  01 0e 00 8c 01 40 00 b4  ScreenViewPort 270,140,320,180 (preview)
2021->2007 D8/01 fkt=C04 op=0 (Set)  00 d5 00 00 03 55 01 e0  ScreenViewPort 213,0,853,480 (full screen 16:9)
```
Stop (t=762 and t=813):
```
2021->2007 D8/01 fkt=C02 op=6  35 1d          StopVideo
2021->2008 D7/01 fkt=061 op=6  35 1d 16 01    RemoveVideoConnection(source 0x16, sink 0x01)
2021->2007 D8/01 fkt=C05 op=0  00 00          CurrentVideoSource = none
```
Source 0x16 is the multimedia player (Cinemo output 1, windows `CinemoVideo1_TaskA/B`). VideoApp then itself sets
Src-pos/Src-size/Visibility at the DisplayManager, starts the NVIDIA capture, and configures the WAL video layer
(`CPVideoSinkWALController`, `WalHmiInterface::setViewport`).

## Plan for Android Auto
1. Our decoder keeps running through io-nme, but with the stock output: `NmeCmdLine -vd NmeDeviceScreen -vi
   "?video-output-id=1&...&video-window-class=CinemoVideo1_TaskA,CinemoVideo1_TaskB"`. This was already tested yesterday (21 fps
   decoded, window created). That removes the YUV pipe, the RGBA conversion, and the sprite uploads.
2. A new tool `nbt_video_route` (DSI client like nbt_knob) sends the start sequence above. Source area 0,0,800,300 (our
   AA content), ScreenViewPort 0,0,1280,480 (full screen, factor 1.6 in both directions). To finish, it sends the stop sequence.
3. If the HMI layer lies above the video layer, reverse the order with `WalHmiInterface::setZOrder`, or design the AA side
   (holding page 13) with transparent content.

## Open points before the first send test
- Send format of DSI request 0x2 (`processMessage`): `u32 clientId` + MessageType. Unclear are the transfer type and variant
  (received: tx=0, var=2/0) and the sender address (our own deviceId 0x206x or that of the HMI). This will be derived from HmiMain3D or
  libimp_sys_most_base_nbt.so.11.
- How the HMI reacts to a foreign connection with source 0x16: the multimedia player may consider the source its own.
  Possibly a different, unused source ID would be better.
- Risk: wrong messages to VideoApp can disturb the video chain. A restart is possible, but no data loss.
  Every send test only with approval.
