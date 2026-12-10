# Car appointment: native video output over the stock Cinemo path
Status 6 November 2026. Prepared without a vehicle. None of this has been run on the NBT so far.

## What is proven offline
- `NmeCmdLine` (Cinemo 1.24.13, platform `qnx_gf650`, Harman NBT branch) has built-in options for video output:
  `-vd <device>`, `-vi <device ID>`, `-vl <GF video layer>`, `-vs <GF subtitle layer>`, `-x/-y/-xx/-yy` (window size/position),
  `-va <1 keep|2 fill|3 stretch>`, `-f` (full screen). `-n` sets ONLY the null renderer (that is what the PNG path uses).
- `libNmeVideoDevice.so` contains the device classes `NmeDeviceScreen` (libscreen), `NmeDeviceGF` (libgf), `NmeDeviceIow` (libiow),
  `NmeDeviceCallbackVideo`, `NmeDeviceNullVideo`, `NmeDeviceConsole`.
- The devices read their settings from the device ID as a URL parameter string: `something?key=value&key2=value2`
  (parser `NmeString::get_url_parameter` in libNmeBaseClasses: first `?`, then split at `&`, compare `key=`).
  Known keys: `hmi-window-class`, `video-window-class`, `video-subpicture-window-class`, `hmi-layer-id`, `video-layer-id`,
  `video-subpicture-layer-id`, `video-output-id` (GF), `display`, `windowpos`, `windowsize`, `handle-events`, `video-subpicture-sw-scale`.
  Which values the series uses is NOT established offline. The inventory provides that.
- Stock processes (old process list): `io-nme -vv` (Cinemo service, /dev/io-nme), `io-media-cinemo -c /opt/mm/etc/io-media-cinemo.cfg -D`,
  `io-media-generic -c /opt/mm/etc/io-media-generic.cfg -D`, `mme-becker -c /opt/mm/etc/mme.conf -v -S`, `io-msvdx -v`,
  `/bin/screen`, `DisplayManagerScreen`, `WalServer 72`, `nvkdserver`, `HmiMain3D`. Hardware: Intel Poulsbo (`pci-poulsbo`, /dev/msvdx) plus NVIDIA GPU.
- Hypothesis (high but unproven probability): `NmeCmdLine` is only a client of the shared `io-nme`; the video device is created in the
  service. The comment in `test_decoder_deadline.c` and the SIGPIPE read guard of the raw FIFO fit this. The inventory
  (`libs`: loaded libraries and open files of io-nme) decides this.

## Prepared tools
| Tool | Purpose |
|---|---|
| `scripts/Inspect-NbtVideoRoute.sh` | read-only inventory, section by section, each section bounded (dry-checked in the VM) |
| `scripts/Collect-NbtVideoRoute.ps1` | runs all sections over the open SSH session, results to `build/native-video-route-20261106/vehicle-<time>/` |
| `src/android_auto/nbt_video_runner.c` | bounded starter for a custom `NmeCmdLine` with freely selectable arguments (SIGTERM, then SIGKILL, no core dumps) |
| `scripts/Test-NbtNativeVideo.ps1` | `Stage` (binary and clip into RAM, read-back via SHA-256), `Run`, `Status`, `Cleanup` |
| `build/native-video-test-20261106/` | `video_runner` (built and tested in the VM), `pattern-800x480.mp4/.h264`, `manifest.json` |

Checked in the VM: compilation, error cases (rc 2), time limit (`forced=1`, rc 124), normal end (rc 0). Stage, read-back, Run, Status and
Cleanup were rehearsed with a test worker against the VM through the real `nbt_request.py` protocol (files read back byte-identical).
Not checked: real rendering. That is only possible in the vehicle.

## Procedure in the car
0. Cable and ignition. `Ethernet` must be "Connected". In a separate terminal start `python .local\nbt_ssh_session.py` and enter the root password yourself. Keep the window open.
1. Inventory (read only, about 1–2 minutes):
   `.\scripts\Collect-NbtVideoRoute.ps1`
   Afterwards there are results for: processes, loaded libraries and open files of io-nme/io-media-cinemo/mme-becker/Screen/Wal/HMI,
   `/opt/mm/etc/io-media-cinemo.cfg`, filtered `mme.conf`, device files, graphics configuration, `use` texts, filtered slog lines.
2. Evaluation (here, offline): From `io-media-cinemo.cfg` and the loaded libraries of io-nme, the device (`NmeDeviceScreen|Iow|GF`),
   device ID and possibly the layer of the series playback are read off. Only then are there test parameters. Do not guess.
3. Plain test with a known clip (RAM, leaving no residue):
   `.\scripts\Test-NbtNativeVideo.ps1 -Action Stage`
   `.\scripts\Test-NbtNativeVideo.ps1 -Action Run -Device <from inventory> -DeviceId '<from inventory>' -Layer <from inventory> -Seconds 8`
   The user watches the display. A run is limited to at most 20 s. Then `-Action Cleanup`.
4. Abort criteria: HMI flickers/hangs, iDrive restarts, `io-nme` disappears, audio of the series functions drops out → stop immediately, document
   the finding, do NOT repeat the attempt. An earlier EGL attempt ended with a crash and restart.
5. If the clip is visible and ends cleanly: live connection (see below). The PNG path stays unchanged as a fallback.

## Live connection after a passed clip test (not yet implemented)
`nbt_native_service.c` today starts `fifo_http`, `native_frames` (PNG) and `decode_runner` (`-n ... -dv raw.fifo`). For native output, in
the same service, depending on an optional file `native-video.args` in the runtime folder, `video_runner 0 ./NmeCmdLine <arguments>
http://127.0.0.1:18765/live.h264` is started instead and `native_frames` is left out. Without the file the behavior stays unchanged. This will only be
implemented once the parameters from step 2/3 are known, so that the working state is not changed without evidence.

## Honest assessment
Done in the sense of "native video output proven" is realistic today if the inventory delivers unambiguous series parameters and the clip test runs cleanly.
Not part of that and still open: frame rate and latency in live operation (20–30 fps is a goal, not proof), full-screen policy with the HMI,
audio, controller input, boot autostart, long-term stability.
