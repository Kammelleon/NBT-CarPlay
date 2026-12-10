# Handoff: publishing on GitHub (status 8.11.2026)

Goal: make the project available to the community on GitHub, with an installer app (Windows + macOS) as a release download.
This note is the task description for the next session. It contains everything from the history so far that is
important for it.

## What works (confirmed in the car)

Tested on a BMW F07 (2014) with the original NBT and a OnePlus 7 Pro.

- **Android Auto over USB:**
  - Wired, without additional hardware.
  - Full screen 800x480 in hardware video (Cinemo NmeDeviceScreen + VideoApp over MOST), about 23 fps, about 27 % CPU.
  - DPI 100 (`vid.dpi`).
- **iDrive controller:**
  - Turning = rotary.
  - Tilting = DPAD.
  - Pressing = OK, BACK = back.
  - MENU / MEDIA / NAV / COM / OPTION leave AA, which keeps running in the background.
- **Menu entry Multimedia → Android Auto:**
  - Shows the status.
  - Starts the service automatically, 15 s after the HMI start.
  - Brings a running AA to the front immediately.
- **Holding logic:** 8 nested holding states, at most 6 focus events per minute. This fixes the error
  "connected, but no picture until restart": 30 min test without failure.
- **Any Android phone:** no phone-specific configuration. TLS "chain" accepts any Google Automotive Link chain.

## Known limitations (belong in the README)

- No sound over AA. Music runs over Bluetooth, calls work. Plan: docs/AA-AUDIO-PLAN.md.
- Resolution 800x480: The hardware capture (dev-nvideocapture) is limited to WVGA. 720p was tested: not
  sharper, more input delay.
- Better switch off split screen in iDrive (OPTION → split screen off).
- A menu item "Restart system" was built, but did nothing in the car. It has been removed again. Cause unclear,
  candidates: button transition, uptime protection < 120 s, `shutdown` from the HMI process. Do not build it in again without logs.
- Tested only with one vehicle and one phone. Other NBT software versions (I-levels) and NBT Evo are untested.
  NBT Evo has a different DSI library.
- Prerequisite: SSH root access to the NBT. The installer does not set this up.

## Installer (new, in `installer/`)

- **Program:** `nbt_aa_installer.py`
  - Tk interface (IP, port, user, password) and CLI.
  - paramiko, exec channels only (no SFTP needed).
  - Functions: install/update, uninstall, diagnostic logs as ZIP.
  - Language automatically German/English.
  - Checks beforehand QNX, `/var/opt/hmi/data/rw`, NmeCmdLine, Cinemo XML, DSI library, DisplayManager and a
    possibly installed NbtAad.
  - Every file: `.tmp` → read back and compare → chmod → mv. The plugin manifest comes last.
- **Payload:** `make_payload.py` collects the payload into `installer/payload/` (+ manifest.json with SHA-256).
  - Sources: `build/aa-entry-20261106/` (service, knob, hwvideo, decoder, plugin) and
    `build/native-prototype-20261106/package/` (accessory_window, fifo_http, PEMs).
  - Aborts if `libNbtAndroidAuto.so` is older than `aa_entry_plugin.cpp`.
- **Builds:**
  - `build_windows.ps1` → `installer/dist/NBT-AndroidAuto-Installer.exe` (onefile, about 18 MB, window starts, tested).
  - `build_mac.sh` → .app, must be built on a Mac, unsigned. Alternatively `python3 nbt_aa_installer.py`.

**Status 8.11.2026:**
- The plugin was rebuilt without restart code (18085 bytes, logic as in the 30-min test).
- The payload is version 2026.11.08. installer/dist/NBT-AndroidAuto-Installer.exe is built with this payload and
  paramiko 3.5.1.
- Tested in the QNX VM via a --root test folder: install, update (15 s), logs ZIP and uninstall
  run without errors, oot.sh passes sh -n, no .tmp leftovers remain.
- Not yet run on the real car. The user types the password themselves.

**Important findings:**
- **paramiko must be < 4:** The NBT (like the VM) has OpenSSH 5.2 and only offers ssh-rsa host keys.
  paramiko 4+ rejects that ("Incompatible ssh peer"). Fixed in installer/requirements.txt and the build scripts.
- **Smart App Control blocks the unsigned .exe:** Windows 11 with Smart App Control switched on (active on this
  PC) reports "An application control policy has blocked this file".
  - For the release a code signature is needed (e.g. free via SignPath Foundation for open source, or a
    own certificate).
  - Otherwise only the Python route remains. Explain in the README. Do not recommend that users switch off Smart App Control.
- **macOS:** The app is unsigned and not notarized. Gatekeeper requires right click → Open. For clean
  distribution an Apple Developer account is needed.

Plugin build in the VM (192.168.56.10, user nbtbuild). After every VM start at the VM console as root:

```
slay dhcp.client; ifconfig en0 192.168.56.10; /usr/sbin/sshd
```

Then:

```
cd ~/.nbt-build/aa-entry-20261106
qcc -V4.4.2,gcc_ntox86_cpp-ne -O2 -Wall -Wextra -shared -fPIC -fno-exceptions -fno-rtti -Wl,-z,defs -I. \
  aa_entry_plugin.cpp -o libNbtAndroidAuto.so -L$HOME/.nbt-build/idrive-hello-20261105 -lAppFramework.A -lCoreFramework.A
```

QNX environment: `QNX_HOST=/usr/qnx650/host/qnx6/x86`, `QNX_TARGET=/usr/qnx650/target/qnx6`, `PATH=$QNX_HOST/usr/bin:$PATH`.

## Blockers and mandatory points before publishing

1. **License:** Parts come from NBT-AAD (nanaisu, https://github.com/Sq00ky/Supra-iDrive6-Android-Auto) under
   PolyForm-Noncommercial-1.0.0:
   - `src/android_auto/knob/ref/`,
   - `aa_cryptor_mbedtls.cpp`, `accessory_window.c`, `oneplus_aoa.c`, `tls_usb_probe.cpp`, `aa_cryptor.hpp`.

   Consequences:
   - The whole project can therefore only be published non-commercially. The license text and all
     "Required Notice:" lines must be supplied (`src/android_auto/LICENSE.NBT-AAD.md`).
   - For our own parts choose a compatible license, or the same PolyForm NC.
   - For mbedTLS (Apache-2.0) add the NOTICE hint.
   - The user decides.
2. **Head unit identity:** `cert.pem` / `key.pem` / `ca.pem` are the public identity from NBT-AAD and go
   into the payload.
   - Check origin and license.
   - Disclose in the README.
   - Do not put in the Git tree (`.gitignore` has `*.pem`), only in the release asset.
3. **Do not publish proprietary material:**
   - `.local/` contains dumps of BMW/NVIDIA/Cinemo libraries (e.g. `aa-libEGL-root.so`, `aa-libwal_nvidia.so`,
     `aa-NmeCmdLine`), vehicle captures, SSH configurations, known_hosts and key paths. Exclude completely.
   - Exclude `build/` as well.
   - The QNX SDP 6.5 is license-bound: only describe, do not include.
4. **Personal data:** First name of the developer and local paths (e.g. key paths) in (done 9.11.2026):
   - `HANDOFF.md`,
   - `scripts/Upload-NbtAaTest.ps1`,
   - `scripts/Update-NbtAaPackage.ps1`.

   Replace by parameters or placeholders. Vehicle IP 169.254.199.99 is the NBT default and may stay.
5. **Git:** In the project folder `git` is not in the PATH on this PC.
   - Check the repo state.
   - Before the first push, review the history for accidentally committed binaries, keys and `.local` contents.
     If necessary a fresh repo with a clean state.
6. **Liability/safety in the README:** Intervention in the head unit, no warranty, operation while driving only within the
   road traffic regulations (StVO). Do not use BMW trademarks or logos as the project logo.

## Proposal for the repo structure when publishing

- `README.md`, new, for end users:
  - What it is and which prerequisites apply.
  - Download of the installer, operation, known limitations, uninstall, logs for bug reports.
- `installer/`: source of the installer. The payload is not checked in.
- `src/`, `scripts/`, `docs/`: technical documentation. Move outdated experiments (WAL sprite path, PNG fallback, hello plugins)
  to `docs/history/` or delete them.
- GitHub release: `NBT-AndroidAuto-Installer.exe`, macOS .app as ZIP, `payload.zip` (for the Python route),
  SHA-256 sums.
- Optional later: GitHub Actions that builds the exe/app from a release asset `payload.zip`. CI cannot build QNX binaries,
  those keep coming from the VM.

## Safety rules from the project so far (still valid)

- The root password of the car is typed only by the user, never by Claude.
- Never end or restart io-nme or HmiMain3D on the car. Do not copy VM-only libraries into the car.
- Do not resume the WAL sprite path: It led to NVIDIA driver crashes.
