# Stability notice overlay

The emulator displays HmiMain3D's frames and has no separate decoder video window. The QNX guest program
`nbt_notice` uses the decoder's drawing code and font. It defaults to the iDrive appearance. Set
`NBT_EMULATOR_NOTICE_LOOK=picture` for the phone-picture appearance. The notice program and guest GL library log
`NBT_NOTICE` and `NBT_OVERLAY` to `serial_com1.log`. See the emulator setup in `docs/DEVELOPMENT.md` for running
with a proven slot or disabling the overlay.

The notice program replaces the bitmap file atomically with `rename()`. The file starts with eight 32-bit words
`magic` (`NBTO`), `seq`, `visible`, `x`, `y`, `w`, `h`, and `reserved`, followed by top-down, straight-alpha
RGBA pixels. Coordinates give the top-left corner in display pixels. The guest thread starts on the first
`eglSwapBuffers` and forwards the six words from `seq` through `h` and the pixels as bridge record 200. A missing
file hides the overlay. The Windows renderer retains a clean copy of the last frame so it can also publish overlay
changes when iDrive is idle.

The bridge is built into `local/emulator/bridge/` with the emulator's Zig toolchain. The build creates ANGLE import
libraries from the emulator's DLLs and caches them and the Khronos EGL and GLES2 headers in `local/emulator/angle/`.

The notice and the emulated session start at priority 13 because HmiMain3D's priority-12 threads can starve
programs at the default priority. The session loop refreshes phone state every two seconds because the plugin
ignores show requests once that state is eight seconds old. In the stage script, an intermediate `ready` stage
holds for four times the normal interval. Startup links the plugin and reset logs to the serial port and copies
the HMI's BMWOTFagent trace to it after the HMI starts.
