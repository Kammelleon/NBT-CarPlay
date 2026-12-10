# Handoff 2026-11-24: Android Auto as "iPod over Bluetooth" in iDrive

## What works now (confirmed in the car on 2026-11-24)

Under Multimedia a separate entry **"Android Auto"** appears as an Apple device, and only with the OnePlus. It needs no iPhone and nothing in the snap-in.

- **Sound:** The Android Auto music comes over USB and is played by the NBT's own player, without dropouts.
- **Display:** Title, artist, album, cover and length are displayed and match the song that is playing.
- **Control:** Next and Previous work through iDrive or the steering wheel.
- **Instrument cluster:** The title display in the cluster also works (confirmed on 2026-11-24).
- Picture, navigation and control of Android Auto run unchanged over USB.

## How to connect it

The NBT only accepts the Apple entry if the phone **connects over Bluetooth while our service is already running**. Then the pre-switch reads the device info at connection time.

**Way 1, recommended:** First plug the OnePlus in over USB, Android Auto starts. Then the OnePlus connects over Bluetooth. Wait briefly, then choose "Android Auto" in iDrive.

**Way 2, Bluetooth was already connected beforehand:** For example because the phone connected immediately on getting in. Then initially only the normal Bluetooth entry "OnePlus 7 Pro" is there, without sound. In that case, with Android Auto running, **disconnect and reconnect Bluetooth once**, for example Bluetooth off and on again on the OnePlus. After that "Android Auto" appears.

If the OnePlus is not connected over Bluetooth, there is no sound. A fallback to the old player is deliberately not built in, that was the user's wish.

## How it works

| Part | File (source) | On the NBT | Task |
|---|---|---|---|
| Bluetooth audio pre-switch | `src/android_auto/nbt_ipod_tap.c` | `$P/nbt_ipod_tap` | Sits in front of `/fs/avrcp0` (the phone's Bluetooth audio driver) and passes everything through, except: device info `iap status="supported"` (phone counts as an iPhone), sound URL → `wms:/net/hu-intel.nbt//dev/wms/nbtaa`, playback state "playing", track events and track texts from Android Auto |
| Apple driver | `src/android_auto/nbt_aa_ipod.c` | `$P/nbt_aa_ipod` | Occupies `/fs/btipod` (slot for iPod over Bluetooth), delivers title, artist, cover and length, accepts skip commands, answers the greeting 0x80 like the real driver (log off for 2 s, then back), reports changes every 500 ms |
| Own Bluetooth sound source | `src/android_auto/nbt_aa_wms.c` | `$P/nbt_aa_wms` (started by the service as `nbt_a2i_play`) | `/dev/wms/nbtaa`: turns the Android Auto music (audio.fifo) into SBC packets like a real A2DP source, with 48 kHz, quality level 53, 200 ms buffer and rate matching |
| Start script | `scripts/nbt-aa-iap.sh` | `$P/iap.sh` | Starts the pre-switch and the Apple driver as long as the service is running |
| Autostart | `scripts/nbt-aa-boot.sh` | `$P/boot.sh` (old: `boot.sh.pre-iap`) | In Apple mode the service gets `nbt_aa_wms` instead of the old player and starts `iap.sh` |

`$P` = `/var/opt/hmi/data/rw/NbtAndroidAutoRT`. Runtime folder: `/fs/ram3/nbt-aa-native`, with the logs `iap.log`, `btipod.log` and `sound.log`.

**Switches:**
- `touch $P/iap.off`: Apple mode off, at the next start the old way applies again (sound on the Bluetooth entry, without titles).
- `touch $P/iap.verbose`: verbose logs (`iap-tap.log`, `btipod.log`). Only for troubleshooting, the logs grow quickly.

**Install or update:** `powershell -ExecutionPolicy Bypass -File scripts\Start-NbtBtIpodTest.ps1 iapinstall` uploads the three programs, `iap.sh` and `boot.sh`. It becomes active at the next service or NBT start.

## What was found out for this (important for later)

1. **Greeting 0x80:** Recorded with a real iPhone over Bluetooth. The real driver logs off, answers and is back after 2 s. This is also the explanation for the "double plugging in" on the USB route.
2. **Apple slot only for Apple devices:** The media app only accepts `/fs/btipod` if the device info of the Bluetooth audio driver (devctl 0x0e8b) contains `<iap status="supported"/>`. With the OnePlus it says `not_supported` there, the pre-switch changes exactly this line.
3. **Sound:** The NBT's player (io-nme) plays only "wms:" devices for this entry, no HTTP addresses. The format of `/dev/wms/player1` has been recorded: status query devctl 0x40200520 with 32 bytes, `read()` returns 1 byte header plus 8 SBC frames. I wrote the SBC encoder myself and checked it offline: filter bank 64 dB, checksum like real frames, signal-to-noise ratio 65 dB.
4. **Titles:** They come through the Apple driver. For that the player needs notifications on `.FS_info./control` (every 500 ms or on every change). The display takes a list entry relative to the status number. That is why every entry of the title list delivers the running song.
5. **Event format of the Bluetooth audio driver (0x0e37):** recorded and rebuilt in the pre-switch, it is in the source. In the end it was not needed for the display.

Recordings: `.local/car-logs/btipod-20261123-2311` (real iPhone), `wms-20261123` (AAC), `wms-sbc-20261123` (SBC), `btipod-2026112*` (our runs).

## Open

- **Way 2** (disconnect and reconnect Bluetooth) is needed if the phone connects before the service starts. A remedy would be for the service to start earlier or to restart the Bluetooth connection itself. Neither is built.
- `scripts/Restore-NbtAaInstall.ps1` does not know the Apple mode yet. After a wipe, therefore, also run `iapinstall`.
- None of this is committed to git.
