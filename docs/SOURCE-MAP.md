# Source map

What runs on the head unit, which source files it is built from, and how the parts talk to each other. Build commands
and the QNX setup are in [DEVELOPMENT.md](DEVELOPMENT.md), the target layout in [CODE-RULES.md](CODE-RULES.md).
Old experiments and unused sources are on the `attic` branch.

## Folders

| Folder | What is in it |
|---|---|
| `apps/` | one folder per program of the package that is not a phone plugin; `apps/boot/` holds the package's shell scripts |
| `plugins/carplay/`, `plugins/android-auto/` | the two phone sessions |
| `core/contract/` | the names of the files the programs share in `/fs/ram3`, one header per topic |
| `platform/most-dsi/` | the MOST/DSI client and iDrive controller decoder from NBT-AAD |
| `third_party/ffmpeg-config/` | FFmpeg's configuration for `nbt_decoder` |
| `tools/build/` | the build, the same-build proof, the toolchain smoke test |
| `tools/check/` | the code rule checker and its baseline |
| `tools/test/` | tests that run in a QNX VM or against a test client |
| `tools/emulator/` | runs the package in the NBT emulator |
| `tools/car/` | diagnostic programs and scripts for the car |
| `tools/setup/` | sets up a laptop for the car |
| `tools/wireless-bridge/` | the bridge board for wireless CarPlay: `common/` (the relay), `radxa-zero-3w/`, `raspberry-pi-3a-plus/` |

## The processes on the NBT

```
boot.sh (apps/boot/nbt-aa-boot.sh, started by the HMI plugin 15 s after the HMI)
 ├─ native_service ............ supervisor: finds the phone, starts one session after the other
 │   ├─ accessory_window ...... keeps the stock USB stack away from the phone (whole service life)
 │   ├─ nbt_knob .............. iDrive controller (MOST, observe-only) ──▶ input.fifo
 │   └─ per session:
 │       ├─ oneplus_native --switch-aa      phone ▶ Android Open Accessory mode
 │       ├─ fifo_http                       annexb.fifo ▶ http://127.0.0.1:18765
 │       ├─ decode_runner ▶ NmeCmdLine      stock Cinemo player draws into the stock video window
 │       ├─ nbt_hwvideo                     VideoApp (MOST) shows that window in front of iDrive
 │       └─ oneplus_native --capture-video  the Android Auto session:
 │             USB ▶ TLS/protocol (NBT-AAD core) ▶ H.264 ▶ annexb.fifo
 │             input.fifo ▶ key events ▶ phone
 │             navigation status ▶ nav.state
 └─ nbt_cluster ............... nav.state ▶ instrument cluster (MOST HUDTerminal): arrow, distance, street, shields,
                                roundabout exits, lanes (nav.state from Android Auto or from nbt_carplay)
libNbtAndroidAuto.so (loader) ▶ libNbtAndroidAutoMain.so (HMI plugin, slot A or B) ▶ page, settings, About, boot.sh
```

Runtime directory: `/fs/ram3/nbt-aa-native` (RAM). Installed package: `/var/opt/hmi/data/rw/NbtAndroidAutoRT` (the
settings, and the slots `slot-a/` and `slot-b/`, each a complete version) and `/var/opt/hmi/data/rw/Plugins/NbtAndroidAuto`
(the loader and the manifest).

## Programs and their sources

| Program | Sources | Notes |
|---|---|---|
| `native_service` | `apps/supervisor/nbt_native_service.c` | Start here: the file header explains the whole session flow and the mode files. |
| `oneplus_native` | `plugins/android-auto/oneplus_aoa.c` (main, USB/AOA), `plugins/android-auto/tls_usb_probe.cpp` (TLS over USB), `plugins/android-auto/aa_video_capture.cpp` (session glue: video queue, controller input, navigation), `plugins/android-auto/aa_cryptor_mbedtls.cpp` + the NBT-AAD core | Built with `-DNBT_AA_TLS_HANDSHAKE -DNBT_AA_CAPTURE`. |
| `fifo_http` | `apps/legacy-video/nbt_fifo_http.c` | |
| `decode_runner` | `apps/legacy-video/nbt_decode_runner.c` | Explains the NmeCmdLine options and why decoding stays in software. |
| `accessory_window` | `apps/legacy-video/accessory_window.c` | Adapted from NBT-AAD. |
| `nbt_knob` | `apps/knob/` + `platform/most-dsi/` | |
| `nbt_hwvideo` | `apps/legacy-video/nbt_hwvideo.cpp` + `platform/most-dsi/` | Background: [HW-VIDEO-PATH.md](HW-VIDEO-PATH.md). |
| `nbt_decoder` | `apps/decoder/` + FFmpeg 2.8.22 (`third_party/ffmpeg-config/`, `tools/build/ffmpeg_qnx.py`, `tools/build/build_qnx.py`) | Decoder mode (default, `decoder.off` = the old path). Background: [DECODER.md](DECODER.md). |
| `nbt_cluster` | `apps/cluster/nbt_cluster.cpp` + `platform/most-dsi/` | This project's version (roundabout exits and lanes for CarPlay). Background: [CLUSTER-HUDTERMINAL.md](CLUSTER-HUDTERMINAL.md). |
| `nbt_carplay` | `plugins/carplay/` + lwIP, Monocypher, Mbed TLS, libopus, FAAD2 | An iPhone instead of an Android phone: the whole CarPlay session, same FIFOs and state files. GPLv3. Its route guidance for the cluster (`plugins/carplay/link/iap2/iap2.c`, `nav.state`) is this project's. Background: [CARPLAY.md](CARPLAY.md). |
| `libnbt_a2i_shim.so` | `plugins/carplay/calls/a2i/shim.c`, `apps/boot/nbt-a2i-shim.sh` | CarPlay calls in the car's hands-free audio while "Maintain Bluetooth" is ticked. GPLv3. |
| `nbt_reset` | `apps/reset/nbt_reset.c` | "Restart system": diagnostic reset through the car's gateway. GPLv3. [apps/reset/README.md](../apps/reset/README.md). |
| `libNbtAndroidAutoMain.so` | `apps/hmi-plugin/` (`aa_entry_plugin.cpp`, `nbt_image_abi.hpp`, `NbtAndroidAuto.xml`, `make_aa_entry_resources.py`) | The plugin, in a slot. Links against two libraries from the head unit (see DEVELOPMENT.md). |
| `libNbtAndroidAuto.so` | `apps/hmi-loader/aa_loader.c`, `apps/hmi-plugin/NbtAndroidAuto.manifest` | The loader iDrive loads: picks the slot, the USB stick, the broken mark; no library named. |

`platform/most-dsi/` is the MOST/DSI client and iDrive controller decoder from NBT-AAD (PolyForm Noncommercial,
notices kept in every file), adapted to this NBT.

`apps/boot/nbt-aa-boot.sh` (installed as `boot.sh`) starts with this project's restart guard: a head unit that
restarted three times in a row within three minutes of the service's start gets its next start without the service
(`boot.guard`, see the README).

## On the attic branch

The sound path of the versions 2026.11.24.2 to 2026.11.28 made the phone a Bluetooth music device of the car, with
title and cover under Multimedia. Since 2026.12.08 the sound is Valentin Radu's own audio source over USB. The old
path's sources (`nbt_a2i_play.c`, `nbt_aa_wms.c`, `nbt_ipod_tap.c`, `nbt_aa_ipod.c`, `nbt_bt_inject.c`, their
scripts and `config/mfl.map`) and `experiments/` are kept on the `attic` branch.
How that path was found out: [docs/history/HANDOFF-2026-11-12-AUDIO-STABILITY.md](history/HANDOFF-2026-11-12-AUDIO-STABILITY.md)
and [docs/history/HANDOFF-2026-11-24-IPOD-OVER-BLUETOOTH.md](history/HANDOFF-2026-11-24-IPOD-OVER-BLUETOOTH.md).

## The Android Auto core (not in this repository)

The protocol itself (version exchange, TLS, service discovery, channels) is **NBT-AAD's `AASession`**
([Sq00ky/Supra-iDrive6-Android-Auto](https://github.com/Sq00ky/Supra-iDrive6-Android-Auto), `milestone-7/src`, commit
`41975f2`). It is compiled from that upstream checkout with these changes:

- `plugins/android-auto/aa_cryptor_mbedtls.cpp` replaces upstream `aa_cryptor.cpp` (Mbed TLS 3.6.7 instead of OpenSSL).
- `tools/build/aa_session_overlay.py` applies checked edits to upstream `aa_session.cpp` (stricter phase checks, TLS errors).
- [plugins/android-auto/patches/nbt-aad-aa_session-byebye.patch](../plugins/android-auto/patches/) adds the clean session end (`postByeBye`, ByeByeRequest /
  ByeByeResponse) that `aa_video_capture.cpp` uses.
- [plugins/android-auto/patches/nbt-aad-sdr_builder-pixel-aspect.patch](../plugins/android-auto/patches/) adds the pixel aspect ratio for the wide picture mode.
- [plugins/android-auto/patches/nbt-aad-sdr_builder-video-fps.patch](../plugins/android-auto/patches/) lets the service ask the phone for 60 fps (`NBT_VID_FPS`).
- [plugins/android-auto/patches/nbt-aad-sdr_builder-driver-position.patch](../plugins/android-auto/patches/) sends the driver's position (left / right) from
  `NBT_DRIVER_POSITION` (native_service: the car's driving side).
- [plugins/android-auto/patches/nbt-aad-aa_session-video-acks.patch](../plugins/android-auto/patches/) acknowledges video frames once the decoder took them (flow control).

`tools/build/build_all.py` applies all of this automatically and builds every program (see DEVELOPMENT.md).
- `tools/build/mbedtls_legacy_time.py` patches Mbed TLS to accept the old UTCTime format of some phone certificates.

## Tests and diagnostics (VM)

- `plugins/android-auto/test_*.c(pp)`: offline tests run in the QNX VM by `tools/test/Test-QnxTls.py`,
  `tools/test/Test-AndroidAutoCore.py` and `tools/test/Test-AndroidAutoSession.py` (TLS in memory, a simulated phone,
  certificate formats, H.264 splitting, decoder supervision).
- `plugins/android-auto/usb_inventory.c`, `connection_inventory.c`, `tls_capabilities.c`: read-only diagnostics used while
  exploring the head unit.
- `tools/build/hello_nbt.c`: toolchain smoke test (`Makefile`).
