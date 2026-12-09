# NBT CarPlay / Android Auto installer

Installs CarPlay and Android Auto on an original BMW NBT (QNX). Afterwards **ConnectedDrive** has the entry
**CarPlay / Android Auto**. The installer only needs SSH access to the NBT: IP address and root password. The password
is not stored anywhere. Its window is in German or English, following the computer's language.

## First: SSH access

The stock NBT does not accept SSH logins, so SSH has to be unlocked once:

- with **FeatureInstaller**. It can take several attempts, and the last step sometimes reports errors although SSH
  works: test the connection afterwards, e.g. `ssh root@169.254.199.99`;
- or yourself through the debug serial port: [../docs/SSH-ACCESS-SERIAL.md](../docs/SSH-ACCESS-SERIAL.md).

The root password is given in this forum thread (about the NBT Evo in the Toyota Supra):
[SSH access guide (supramkv.com)](https://www.supramkv.com/threads/ssh-access-guide-supra-nbtevo-headunit.24190/).

Unlocking SSH changes the head unit's configuration. Like everything here, you do it at your own risk.

## Use

1. Connect the laptop to the car with the ENET cable, ignition on. The NBT usually answers at `169.254.199.99`.
2. Start the installer:
   - Windows: `NBT-AndroidAuto-Installer.exe`
   - macOS: `NBT-AndroidAuto-Installer.app`; the first time open it with right-click → Open (the app is not signed).
3. Read the safety warnings and the disclaimer on the first page, tick both boxes if they apply, click **Continue**.
   Without both ticks the installer does nothing.
4. Enter the IP address and the password, click **Install / Update**. The **Gateway** field (for **Restart NBT** here
   and **Restart system** on the iDrive page) can stay empty: the installer then looks up the car's gateway itself, or
   keeps the one already stored. **Search** fills the field from the car; an address typed in replaces the stored one.
   If nothing is found, the log says so and the page answers "Gateway not reachable": type the gateway's IP address
   (shown e.g. by ISTA or E-Sys) into the field and install again.
   - A package of JayJay3071's nbt-android-auto 2026.11.28 or older on the head unit (it has other files and another
     menu place): the installer writes nothing and says so. Click **Uninstall** first, restart the NBT, then install.
5. Restart the NBT: answer the installer's question with yes, or click **Restart NBT**. Without a restart the menu entry
   does not appear.
6. Plug in the phone and open **ConnectedDrive → CarPlay / Android Auto**.

**Update:** run the installer of the new release the same way; settings are kept. Every file of the package is written
again. **Install / Update** also resets the start script's restart guard and says in the log if the guard had switched
the service off. **Uninstall** removes exactly the two installed folders. **Save diagnostic logs** downloads the logs as
a zip, e.g. for a bug report: before a file goes into the zip, device addresses are cut to their first three bytes and
the phone's name, serial numbers and telephone numbers are taken out (`privacy.txt` in the zip says what was changed;
please still look through the zip before posting it), and `summary.txt` says how the last sessions ended.
**Credits / licenses** shows who wrote what and under which license.

**Restart NBT** sends the reset from the laptop straight to the car's gateway (UDS hard reset of the head unit through
port 6801, as `nbt_reset` does on the head unit); it needs no login and nothing installed.

## A head unit you are not sure about: install in steps

Nobody can promise that the package runs on every NBT build. The installer says in its log whether the iDrive files
the menu entry is built against are the same as in the test car (`iDrive files: ...`); if they are not, or if you
simply want to go carefully, install in three steps. Keep the laptop connected the whole time.

1. Tick **First installation in steps: menu entry only, service off** and click **Install / Update**. Everything is
   written, but the package is marked as disabled: from the next start of the head unit on the start script starts
   nothing and links nothing, no phone is talked to, only iDrive loads the menu entry. (On a head unit where the
   package already runs, the running service only stops with that restart.)
2. Click **Restart NBT**, then **Watch after restart**. The installer logs in again and again and reports `CALM` once
   the head unit stayed reachable for 3 minutes in a row with the same iDrive process, and says whether iDrive loaded
   the menu entry in this start. It only reads. It cannot tell whether the head unit was restarted at all, and it
   cannot see the screen: look yourself, the menu entry should be there.
3. Unplug the phone, untick the box, click **Install / Update** again (this switches the service on), restart and
   watch again. Only then plug in the phone.

## If the head unit restarts again and again

- Unplug the phone first.
- The start script's restart guard: after three starts in a row that each ended within three minutes of the service's
  start, the next start goes without the service; if that happens twice, the service stays off until the next
  **Install / Update**. It does not see restarts that come later than three minutes, and it does not switch the menu
  entry off.
- **Emergency: switch package off** (terminal: `--cli rescue`): the installer keeps trying to log in for up to 15
  minutes and, with the first login that works, switches the service and the menu entry off with one command. It
  deletes nothing: it writes the file `disabled`, moves the plugin's manifest to `NbtAndroidAutoRT/manifest.off`
  (iDrive finds plugins by their manifest, so it should no longer load the menu entry from its next start on) and
  stops the running service. It reports `SWITCHED OFF` only after it has seen both changes again 5 seconds later,
  and says so if the service is still running or if nothing could be written.
- Without a laptop: put an empty file named `NBTAAOFF` (or `NBTAAOFF.txt`) into the top folder of a FAT-formatted USB
  stick and plug it into the car. The start script looks for it when it starts and for three minutes after that, and
  then marks the package as disabled and moves the manifest away the same way (it does not stop a service that
  already runs; that ends with the next restart). This only works while the start script still gets to run.
- On again in every case: take the stick out first, then **Install / Update** (without the tick for the first step).
  With the stick still in, **Install / Update** stops at its start, before it writes anything. If the stick is
  plugged in while the installation runs, the installer sets the package off again (the file `disabled`, the
  manifest moved away) and says so.

Not tested in a car yet: the USB stick (when the head unit mounts it is not known), the emergency switch-off on a
head unit that is really restarting, and iDrive's start with the manifest moved away. Tested on a PC only
(`scripts/test-boot-guard.sh`, `installer/test_installer_safety.py`).

## What is written to the NBT

| Folder | Content |
|---|---|
| `/var/opt/hmi/data/rw/NbtAndroidAutoRT/` | The service and its programs, certificates, `boot.sh`, `restart.sh`, settings files, CarPlay pairing (`carplay/`), `logs/`, `snapshots/` |
| `/var/opt/hmi/data/rw/Plugins/NbtAndroidAuto/` | The iDrive plugin (menu entry and page) |

Every file is written as `.tmp` first, read back, compared byte by byte and only then renamed. No other system file
is changed. In memory only, gone at the next reboot: at every boot `boot.sh` links the CarPlay call library as the car's
hands-free engine's `/opt/speech/lib/liba2i_client.so` (process manager link, docs/CARPLAY.md; only with "Maintain
Bluetooth" ticked in iDrive's Advanced settings, unticked by default since 2026-12-03), and the service keeps
its state in `/fs/ram3` and `/dev/shmem`. After **Uninstall**, reboot the head unit: the hands-free engine keeps the
library loaded until then (it only passes the car's audio through while no CarPlay call runs).

## Without the app (Windows, macOS, Linux)

```
pip3 install "paramiko>=3.4,<4"
python3 nbt_aa_installer.py
python3 nbt_aa_installer.py --cli install
```

The first line installs paramiko (version 4 no longer supports the NBT's old `ssh-rsa`), the second opens the window,
the third installs from the terminal (`--gateway <ip>` sets the gateway address, otherwise it is searched). Install and
uninstall in the terminal show the safety warnings and the disclaimer first and go on only after "yes";
`--accept-warnings` confirms them without asking (for scripts). Other commands without a window: `--cli uninstall`,
`--cli logs`, `--cli restart` (Restart NBT), `--cli credits`, `--cli watch` (Watch after restart), `--cli rescue`
(Emergency: switch package off); `--cli install --menu-only` is the first step of an installation in steps. The
`payload/` folder must be next to the script.

## For developers

- `python installer/make_payload.py [version]` collects the build's files into `installer/payload/`, with
  `manifest.json` (SHA-256 per file). The folder is not checked in.
- `installer/build_windows.ps1` builds the Windows .exe, `installer/build_mac.sh` the app on a Mac.
- For tests in a QNX VM there are hidden options `--key <ssh-key>` and `--root <test folder>`, which install below a
  test folder instead of the system.
