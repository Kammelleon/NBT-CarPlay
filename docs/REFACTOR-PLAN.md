# Refactor plan

The target layout and the rules for code and comments are in [CODE-RULES.md](CODE-RULES.md). This file says what
moves where and in which order.

The function map in section 4 comes from function names and their position in today's files. Single functions may
end up in another module once their bodies are read.

## 1. Ground rules

- The names of the programs in the package stay (`nbt_knob`, `native_service`, `nbt_decoder` and so on). Only the
  source layout changes, so the installer and `boot.sh` stay as they are.
- Every stage has its own proof. The next stage starts only when the proof passes.
- A stage is one or a few commits that can be reverted as a whole.
- Code under another licence (`knob/ref`, the NBT-AAD session core, FFmpeg) is moved but not split or rewritten.
  `NOTICE.md` gets the new paths in the same commit as the move.

## 2. Stages

| Stage | What | Proof | Car run |
|---|---|---|---|
| 0 | Preparation: valinet merged, rule checker, same-build proof | done | no |
| 1 | Unused code and scripts to the `attic` branch | programs identical (done) | no |
| 2 | Moves only, into the new tree | programs identical (done) | no |
| 2b | `scripts/` sorted into `tools/` and `apps/boot/` | programs identical (done) | no |
| 3 | One list of `/fs/ram3` names in `core/contract/` | programs identical (done) | no |
| 4 | Comments and documentation by the rules | programs identical (done) | no |
| 5 | Splitting the programs into modules, one program at a time | host tests, emulator, stand-ins, then a drive | yes |
| 6 | CarPlay and Android Auto code out of the shared programs: the supervisor's sessions to `plugins/*/launch/` and their modules to `core/supervisor/`, nbt_knob's CarPlay-only call mode to `plugins/carplay/knob/` and its headers to `core/knob/`; the iDrive plugin stays as it is | programs identical (done) | no |

"Programs identical" means `python tools/build/prove_same_build.py BASE NEW [MORE ...]` reports no difference: every
built file is the same byte for byte, has the same machine code where only a path compiled into it changed, or is a
shell script whose only changes are comment lines.

Since stage 2 every build runs `tools/check/ratchet.py`: no file may get more rule problems than
`tools/check/baseline.txt` allows. Stage 4 rewrote the comments of our sources by the rules and moved the longer
explanations into a `README.md` in each folder; the German documents in `docs/` and `docs/history/` are now English.
CarPlay and the programs in `apps/` include headers by their full path; Android Auto and `apps/legacy-video/` keep
short includes, since `tools/test/Test-AndroidAuto*.py` stage their files into one flat folder. What the checker still
reports is for stage 5: file and function length, long code lines.

### Stage 5 order

From the programs that can be checked best on a PC to those only the car can check.

| Order | Program | Checked before the car with |
|---|---|---|
| 1 | `nbt_carplay` | done; host tests, AirPlay end-to-end test, same exported symbols, Codex rounds clean |
| 2 | `nbt_decoder` | done; split into 16 files plus `.inc` parts of the one translation unit with the x87 functions, floating-point code and NVIDIA/WAL/KD call order unchanged, Codex rounds clean |
| 3 | `native_service` | done; journal and guard tests, a 31-scenario trace equal to the old program |
| 4 | HMI plugin | done; 30 files, same exported symbols, a 160-seed host harness trace equal to the old plugin, stack growth measured, Codex rounds clean |
| 5 | `nbt_cluster` | done; one translation unit written as thin `.inc` parts in the old order, program byte-identical to the old one, Codex rounds clean |
| 6 | `nbt_knob` | done; 18 host tests and a 300-seed trace of the whole program equal to the old one |

Android Auto (`oneplus_native`) goes through stages 1 to 4 only. Its code is not split until someone with an Android
phone can test it in a car.

## 3. File map

The tables give the target of stage 5. Stage 2 moved whole files, names unchanged:

| Before | After stage 2 |
|---|---|
| `src/carplay/` | `plugins/carplay/` |
| `src/android_auto/` Android Auto files, its tests and diagnostics, `patches/` | `plugins/android-auto/` |
| `src/android_auto/knob/ref/` | `platform/most-dsi/`, one folder: its files include each other as `car/...` and `most/...`, and splitting it would change PolyForm code |
| `knob/nbt_knob.cpp`, `kombi_list.hpp`, `log_stamp.hpp` and their tests | `apps/knob/` |
| `knob/nbt_cluster.cpp` | `apps/cluster/` |
| `nbt_native_service.c`, `nbt_journal.h` and their tests | `apps/supervisor/` |
| `decoder/nbt_decoder.c`, `nbt_hwdec.h`, `nbt_panel_font.h` | `apps/decoder/` |
| `decoder/ffmpeg/` | `third_party/ffmpeg-config/`; the configure line recorded in its `config.h` keeps the old path, since FFmpeg compiles that text in |
| `nbt_decode_runner.c`, `nbt_fifo_http.c`, `accessory_window.c`, `knob/nbt_hwvideo.cpp`, `h264_sps_timing.hpp` and their tests | `apps/legacy-video/` |
| `knob/nbt_key.cpp`, `idrive/nbt_hmi_peek.c`, `audio/nbt_a2i_beep.c` | `tools/car/` |
| `idrive/aa_entry_plugin.cpp`, `nbt_image_abi.hpp`, `NbtAndroidAuto.xml`, `.manifest`, `make_aa_entry_resources.py` | `apps/hmi-plugin/` |
| `idrive/aa_loader.c` | `apps/hmi-loader/` |
| `idrive/reboot/` | `apps/reset/` |
| `hello_nbt.c` | `tools/build/` |
| `src/README.md` | `docs/SOURCE-MAP.md` |

### 3.1. Shared programs

| Today | After |
|---|---|
| `src/android_auto/nbt_native_service.c` | `apps/supervisor/main.c` + `core/supervisor/*` |
| `src/android_auto/nbt_journal.h` | `core/journal/` |
| `src/android_auto/decoder/nbt_decoder.c` | `apps/decoder/main.c` + `core/video/*` + `platform/nvideo`, `platform/wal`, `platform/kd` |
| `src/android_auto/decoder/nbt_hwdec.h` | `core/video/decode/picture_info.h` |
| `src/android_auto/decoder/nbt_panel_font.h` | `core/video/panel/font.h` |
| `src/android_auto/decoder/ffmpeg/` | `third_party/ffmpeg-config/` |
| `src/android_auto/knob/nbt_knob.cpp` | `apps/knob/main.cpp` + `core/input/*`, `core/audio/*`, `core/telephony/*`, `core/cluster/lists/` |
| `src/android_auto/knob/nbt_cluster.cpp`, `kombi_list.hpp` | `apps/cluster/main.cpp` + `core/cluster/*` |
| `src/android_auto/knob/log_stamp.hpp` | `core/base/log_stamp.hpp` |
| `src/android_auto/knob/ref/most/`, `ref/dsi_client.*` | `platform/most/`, `platform/dsi/` (content unchanged) |
| `src/android_auto/knob/ref/car/`, `ref/aa_keys.hpp`, `ref/nbt_env.hpp` | `core/input/controller/` (content unchanged) |
| `src/idrive/aa_entry_plugin.cpp` | `apps/hmi-plugin/entry.cpp` + `core/hmi/*` |
| `src/idrive/aa_loader.c` | `apps/hmi-loader/loader.c` |
| `src/idrive/NbtAndroidAuto.xml`, `.manifest`, `make_aa_entry_resources.py` | `core/hmi/resources/` |
| `src/idrive/nbt_image_abi.hpp` | `core/hmi/abi/` |
| `src/idrive/reboot/` | `apps/reset/` |
| `apps/boot/nbt-aa-boot.sh`, `nbt-aa-restart.sh`, `nbt-gpu-watch.sh`, `nbt-a2i-shim.sh` | `apps/boot/` |

### 3.2. CarPlay

Done: the files are in module folders under `plugins/carplay/` and the big files are split into thin ones. Function
bodies moved unchanged; long functions are still whole.

| Folder | What is there |
|---|---|
| `main.c`, `ncm_link.c`, `relay.c`, `program.h` | the program: start, the USB NCM link, the wireless relay |
| `carplay.h` | declarations shared by the modules |
| `util/` | log, names, phases, random numbers, files, clock |
| `usb/` | the USB stack, configuration, NCM interfaces, transfers |
| `net/`, `net/lwip_port/` | NCM framing, the lwIP and POSIX network stacks |
| `link/lockdown/`, `link/acp/`, `link/iap2/` | lockdown and pairing, the Apple chip, iAP2 by message group |
| `airplay/`, `airplay/bplist/`, `airplay/crypto/` | the AirPlay receiver by request, property lists, crypto |
| `screen/` | the screen stream, its thread and the video output |
| `audio/` | queues, stream input, outputs, gain, mixer, microphone |
| `calls/`, `calls/callplan/`, `calls/callshm/`, `calls/a2i/` | call state and audio, the call plan, the A2I shim library |
| `input/` | knob and touch input |
| `tools/car/carplay_probe/` | the first-steps probe |
| `*/test_*_host.c` | PC tests next to the module they test |

### 3.3. Android Auto

| Today (`src/android_auto/`) | After (`plugins/android-auto/`) |
|---|---|
| `oneplus_aoa.c` | `apps/android-auto/` + `usb/aoa.c` |
| `aa_video_capture.*`, `h264_annexb.hpp`, `h264_sps_timing.hpp` | `video/` |
| `aa_media_out.*`, `aa_mic.*` | `audio/` |
| `aa_cryptor*.{hpp,cpp}`, `tls_usb_probe.*` | `tls/` |
| `LICENSE.NBT-AAD.md`, `patches/nbt-aad-*.patch` | `session/` |
| Android Auto `test_*` files | next to their module |

Open: `nbt_decode_runner.c`, `nbt_fifo_http.c`, `accessory_window.c` and `knob/nbt_hwvideo.cpp` are in the package but
belong to the video path used before `nbt_decoder`. Either `apps/legacy-video/`, or out of the package once it is
shown that `boot.sh` no longer starts them.

### 3.4. On the `attic` branch (stage 1, done)

The `attic` branch keeps the tree as it was before stage 1. Removed from this branch, since no build script,
package or live script uses them:

- the old Bluetooth sound path: `src/android_auto/nbt_a2i_play.c`, `nbt_aa_wms.c`, `nbt_ipod_tap.c`, `nbt_aa_ipod.c`,
  `nbt_bt_inject.c`, `config/mfl.map` and their scripts (`nbt-aa-iap.sh`, `nbt-aa-bt-inject.sh`,
  `Start-NbtBtInjectTest.ps1`, `Start-NbtBtIpodTest.ps1`, `Restore-NbtAaInstall.ps1`, `car-btipod-test.sh`,
  `car-bt-inject-test.sh`, `car-iap-fake.sh`, `car-wms-tap.sh`);
- `scripts/Update-NbtAaPackage.ps1`, which writes into the package folder without slots;
- `src/idrive/check_plugin.c`;
- all of `experiments/` (60 files).

Kept, because something still uses them: `audio/nbt_a2i_beep.c` (built as a test program), `src/hello_nbt.c` (the
`Makefile` and `docs/DEVELOPMENT.md`), `usb_inventory.c`, `connection_inventory.c` and `tls_capabilities.c`
(`scripts/Test-AndroidAutoCore.py`). Stage 2 put them in `tools/car/`, `tools/build/` and `plugins/android-auto/`.

`nbt_key.cpp` and `nbt_hmi_peek.c` are built but are diagnostic tools: `tools/car/`.

### 3.5. `scripts/` (stage 2b, done)

| Group | Files | After |
|---|---|---|
| Build | `build_*.py`, `ffmpeg_qnx.py`, `build-ffmpeg-qnx.sh`, `carplay_deps.py`, `mbedtls_*.py`, `aa_session_overlay.py`, `gen_panel_font.py`, `local_setup.py`, `compare_with_release.py`, `prove_same_build.py`, `Invoke-QnxBuild.ps1` | `tools/build/` |
| Emulator | `emulator.py`, `emulator/` | `tools/emulator/` |
| Tests | `carplay_test.py`, `carplay_wireless_test.py`, `Test-*.py`, `test_aa_tls_inspection.py` | `tools/test/` |
| Package | `nbt-aa-boot.sh`, `nbt-aa-restart.sh`, `nbt-gpu-watch.sh`, `nbt-a2i-shim.sh`, and their tests `test-boot-*.sh` | `apps/boot/`: they are programs of the package, so they sit with the others |
| Car | `car-*.sh`, `Inspect-*`, `Install-*`, `Upload-*`, `nbt-cluster-trace.sh`, `nbt_reset.py`, `Audit-NbtMediaAbi.py`, `tools/nbt_request.py`, `tools/nbt_ssh_session.py` | `tools/car/`; which of them are one-off and go to `attic` is decided one by one later |
| Laptop setup | `Setup-Laptop.ps1`, `Connect-QnxBootstrap.ps1`, `Initialize-QnxTrust.ps1`, `verify-host-key.cjs` | `tools/setup/` |

`radxa/` is now `tools/wireless-bridge/`; `config/` stays.

### 3.6. `/fs/ram3` names (stage 3, done)

The files the programs share in `/fs/ram3` are listed in five headers in `core/contract/`: `ram3_package.h`,
`ram3_screen.h`, `ram3_car.h`, `ram3_audio.h` and `ram3_phone.h`. Each entry says what the file means and who writes
it. The C sources use those names only; `tools/check/check_rules.py` reports a `/fs/ram3` path written anywhere else,
and `tools/check/check_shell_names.py` checks the paths in `apps/boot/*.sh` against the list.

Found while listing them, nothing removed:

| Name | What is odd |
|---|---|
| `RAM3_CALLINFO`, `RAM3_HMIDISPLAY`, `RAM3_KEYPOSITION` | the plugin writes them, nothing reads them |
| `RAM3_CARPLAY_TRUST`, `RAM3_ACP_CERT`, `RAM3_REBOOT_LOG` | written, read only by people looking at the unit |
| `RAM3_DRIVE_SIDE_CAR` | the supervisor reads it, nothing writes it |
| `RAM3_CP_MIC_RAW`, `RAM3_CP_SKIP_MS`, `RAM3_CP_DUMP_CALL` | test switches made by hand |
| `RAM3_TRACE_FIFO` | never created on purpose: a trace-only knob writes nowhere |

The settings folder `/var/opt/hmi/data/rw/NbtAndroidAutoRT` could get the same kind of list later.

## 4. Function map of the large files

Line numbers come from the files before the merge of `4355f6b`. After it, `nbt_knob.cpp` is about 60 lines longer
from line 2400 on (new volume handlers) and the other files differ by a few lines.

### 4.1. `nbt_knob.cpp`

| Lines | Functions | Module |
|---|---|---|
| 131–233 | `forward`, `onC20`, `onE5`, `hardKeyMsg`, `rebaseMsg` | `core/input/controller/` |
| 235–416 | `wheelKey` … `wheelLongIfNeeded`, `onPanelSkip` | `core/input/wheel/` |
| 423–453 | `sessionRunning`, `carPlaySession`, `mediaState` | `core/contract/session` |
| 454–671, 2093–2218, 2269–2355 | `sourceNotification` … `onSourceResult`, `onSource`, `playSwitchIfNeeded`, `restoreSourceIfNeeded` | `core/audio/source/` |
| 672–1162 | `telModeOff`, `bt*` (20 functions) | `core/audio/bluetooth/` |
| 1163–1217, 1342–1480 | `isBmwMicConnection`, `noPlayInCall`, `onHfData`, `hf*`, `siriMicIfNeeded` | `core/telephony/handsfree/`, `voice/` |
| 1218–1341 | `onScr*`, `screenIfNeeded`, `redirect*`, `telPhoneApp` | `core/input/redirect/` |
| 1481–1792 | `onAmData`, `amSend`, `tel*` (12 functions), `nadRemove` | `core/telephony/call/` |
| 1793–1846 | `voiceResume`, `onVoiceButton`, `voiceIfNeeded` | `core/telephony/voice/` |
| 1847–2092 | `callOver`, `callState`, `onTelephone`, `telStatusIfNeeded`, `telCpOnly`, `callIfNeeded` | `core/telephony/call/` |
| 2225–2268, 2538–2655 | `favMsg`, `pressFavourite`, `favouritesIfNeeded` | `core/input/favourites/` |
| 2356–2447 | `onTripStatus`, `onVolume` and the wheel and knob volume handlers, `tripIfNeeded` | `core/status/` |
| 2448–2751 | `listenIfNeeded`, `resumeBackIfNeeded`, `openMode`, `leaveForIdrive`, `tuiKeysIfNeeded`, `oemIfNeeded`, `sendHmiKey` | `core/input/hmi_keys/` |
| 2752–2898 | `onKnob` | `core/input/controller/dispatch` |
| 2899–3007 | `notifyAll`, `onTap`, `probe` | `tools/car/` |
| 3008–3503 | `onKombi`, lists and menus (40 functions) | `core/cluster/lists/` |
| 3504– | `main` | `apps/knob/main.cpp` |

### 4.2. `aa_entry_plugin.cpp`

| Lines | Functions | Module |
|---|---|---|
| 144–210 | `holdText` | `core/hmi/pages/hold/` |
| 211–282 | `slot*` | `core/hmi/slots/` |
| 283–405 | `flagSet`, `flagWrite`, `gaugeStep`, `dpiChoice`, `choice*`, `writeGainLive` | `core/hmi/settings/` |
| 406–452 | `logCount` | `core/hmi/pages/logging/` |
| 453–613 | `launchService`, `provenThread`, `plog`, `statusText`, `readStatus` | `core/hmi/service/` |
| 614–825 | `cds*`, `powerValue`, `onKeyPosition`, `onHmiDisplay`, `onPdc`, `onCallInfo`, `onTrip` | `core/hmi/cds/` |
| 826–1390 | page classes, to be mapped when the file is split | `core/hmi/pages/` |
| 1391–1502 | `showTooEarly`, `csBack`, `callScreenStep` | `core/hmi/call_screen/` |
| 1503–1733 | `TargetPoll`, `KeyWatch`, `Checker`, `RedirectCheck`, `Verifier`, `BackTo` | `core/hmi/focus/` |
| 1734–1840 | `runSlotProgram`, `sysAskFocus`, `slotAskFocus`, `sysGoFocus` | `core/hmi/pages/restart/` |
| 1855–1944 | `oeMaps` … `oeFuncByPushRef` | `core/hmi/takeover/memory` |
| 1945–2161 | `oeVtable*`, `oeTiName`, `oeBaseOffset`, `oeCopyVtable`, `oeFindSlot` | `core/hmi/takeover/rtti` |
| 2162–2465 | `oeResolve*`, `oeApplyRowLabelLocked`, `oeProcessLeaveBack` | `core/hmi/takeover/resolve` |
| 2466–2753 | `oeHook*` (17 functions) | `core/hmi/takeover/hooks` |
| 2754–2997 | `oeTakeoverAttempt`, `oeRestoreVtables`, `oeDeferredTick` | `core/hmi/takeover/attempt` |
| 2998– | `create`, `destroy` | `apps/hmi-plugin/entry.cpp` |

### 4.3. `nbt_decoder.c`

| Lines | Functions | Module |
|---|---|---|
| 224–264 | `now_us`, `say`, `read_number`, `on_signal` | `core/base/` |
| 265–586 | `car_open`, `car_stream_with`, `car_release`, `car_close`, `car_present*`, `window_set` | `platform/nvideo/`, `platform/wal/` |
| 587–945 | `panel_glyph` … `panel_compose` | `core/video/panel/` |
| 946–1386 | `shape_samples`, `corner_mask`, `sub_*`, `panel_open`, `box_*` | `core/video/panel/subpicture` + `platform/nvideo/subpicture` |
| 1387–1601 | `vol_*`, `seg_dist2` | `core/video/panel/volume` |
| 1602–1702 | `round_cover`, `fps_*` | `core/video/panel/fps` |
| 1703–1850 | `side_of`, `layout_poll`, `settings_poll`, `panel_policy` | `core/video/panel/policy` |
| 1851–1960 | `display_pause`, `display_resume`, `display_thread`, `post_picture` | `core/video/present/` |
| 1961–2114 | `session_running`, `car_value`, `camera_coming`, `window_policy`, `stats_maybe` | `core/video/window/` |
| 2115–2331 | `hw_*`, `car_reconfigure_hw` | `core/video/decode/hw` |
| 2332–2505 | `decoder_open`, `decoder_reset`, `to_nv12`, `decode`, `picture_out` | `core/video/decode/` |
| 2506–2601 | `nal_unit`, `read_session` | `core/video/feed/` |
| 2602– | `run`, `kd_main`, `usage`, `main` | `apps/decoder/main.c` |

The frame path (`nal_unit`, `decode`, `hw_render`, `post_picture`) stays in as few files as possible: qcc 4.4.2 does
not optimise across files.

### 4.4. `nbt_native_service.c`

| Lines | Functions | Module |
|---|---|---|
| 63–98 | `stopped`, `ms` | `core/base/` |
| 99–177 | `journal` | `core/journal/` |
| 178–383 | `guard_*`, `log_guard`, `old_logs`, `own_log_appends` | `core/supervisor/logs/guard` |
| 384–509 | `alive`, `end`, `status_text`, `noted`, `file_tail`, `session_end_noted` | `core/supervisor/children/`, `state/` |
| 510–601 | `log_kind`, `log_scan`, `log_trim`, `log_place` | `core/supervisor/logs/` |
| 602–739 | `spawn`, `report`, `step`, `keep_reported` | `core/supervisor/children/`, `state/` |
| 740–901 | `ignored`, `ignore_dev`, `find_phone`, `log_has`, `reset_phone` | `core/supervisor/phones/` |
| 959–1085 | `is_decoder`, `keep_decoder`, `decoder_ready` | `core/supervisor/decoder/` |
| 1086–1186 | `side_*`, `drive_side`, `interface_dpi` | `core/supervisor/car_config/` |
| 1187– | `main` (731 lines) | `apps/supervisor/main.c` + the session loop; in stage 6 each plugin's start moves to `plugins/*/launch` |

## 5. Open decisions

1. Whether to offer valinet stages 1 to 4 (the programs stay identical, so they are easy to take) or keep the layout
   to this fork.
2. Whether the old video path (`decode_runner`, `fifo_http`, `accessory_window`, `nbt_hwvideo`) stays.
3. Who can test Android Auto in a car if its code is ever split.
4. Whether every file gets an SPDX line matching `NOTICE.md`, so the licence of each file shows in the file itself.
5. Whether shared state between files (`g_box` in the decoder, the knob's Bluetooth state, the supervisor's
   `g_side_env`, `g_dpi_env` and `g_logs`) goes behind functions. That changes code that is byte-identical today.

## 6. Where the refactor stands

Stages 0 to 6 are done. Against `main`, 17 of the 24 built files are byte-identical; `nbt_carplay`,
`libnbt_a2i_shim.so`, `native_service`, `nbt_knob`, `nbt_decoder` and `libNbtAndroidAutoMain.so` differ because they
were split (each step proven on its own), `nbt_carplay_probe` differs in bytes only, and `NbtAndroidAuto.xml` and
`boot.sh` differ in comments only. The installer payload has the same 26 files with the same targets and modes.

Not done:
- a drive with each changed program, one program per drive;
- the wireless test's audio part, which needs ffmpeg in the test image (the Bluetooth, pairing and tunnel parts pass);
- the iDrive plugin's CarPlay screens stay in `apps/hmi-plugin/`;
- Android Auto and `apps/legacy-video/` are not split (see decision 3);
- low review points on `tools/check/` (header-only plugin interfaces, folder-boundary match for private headers,
  `launch` as a reserved app name, fixture licence lines) and on the open decoder builder.
