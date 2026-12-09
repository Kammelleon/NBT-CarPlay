# NBT CarPlay / Android Auto installer

Installs CarPlay and Android Auto on an original BMW NBT (QNX, coded with REMOTE_HMI and TERMINALUI active).
Afterwards **holding BACK** on any iDrive screen opens **CarPlay / Android Auto** (there is no menu entry). The installer only needs SSH access to the NBT: IP address and root password. The password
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
5. Restart the head unit: click **Reboot head unit** or hold the power button for about 30 s.
6. Plug in the phone: it comes up by itself at the first connection after the car starts; later hold BACK.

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

## Slots and the USB stick

The NBT keeps two complete versions, **slot A** and **slot B**. An install goes into the slot that is not running, so
the version you had stays next to it; the **Slot** field (`--slot a` / `--slot b` on the command line) chooses one,
e.g. to keep a version you trust in A and try new ones in B. The new slot is used from the next start of iDrive.
iDrive's **Settings > About** shows the version in each slot and which one is in use, and switches to the other one
with **Reboot and use slot B** (or A).

A slot whose start did not run 2 minutes (iDrive or the head unit went down) is taken for broken and not started
again: the other slot is started instead, or nothing when that one is empty or broken too. About shows it. Choosing a
slot again (About, installing into it) gives it another try. Reboots through the page, the installer and
`nbt_reset` do not count; resetting the head unit by hand within 2 minutes of iDrive's start does.

If iDrive does not come up properly, a **USB stick** (FAT32) switches this project off without a laptop: put a file
named `disable_aacp.txt` at its root (its content does not matter; Windows Explorer, when it hides extensions, shows it
as `disable_aacp`), plug the stick into the car's USB port and restart iDrive. While the stick is in, nothing of this
project is loaded (no page, no service), whatever else is set. The stick is only looked at, never written to. Take it
out and restart: everything is as before. Not tried in the car yet: whether the NBT has mounted the stick
(`/fs/usb0`) by the time iDrive loads the plugin.

## What is written to the NBT

| Folder | Content |
|---|---|
| `/var/opt/hmi/data/rw/NbtAndroidAutoRT/` | Settings files, CarPlay pairing (`carplay/`), `logs/`, `snapshots/`, the slot file `slot`, and the two slots `slot-a/` and `slot-b/`: each a complete version (the iDrive plugin and its pages, `boot.sh`, the programs, the certificates) |
| `/var/opt/hmi/data/rw/Plugins/NbtAndroidAuto/` | The small loader iDrive loads, which loads the plugin of a slot, and its manifest |

Every file is written as `.tmp` first, read back, compared byte by byte and only then renamed. The slot being written
is marked first and only named in the slot file once it is complete, so a lost connection never leaves a half
version in use; the loader and the manifest are swapped in together. No other system file is changed. In memory only,
gone at the next reboot: the loader's link `/fs/ram3/nbt-aa-slot` to the running slot; at every boot `boot.sh` links the CarPlay call library as the car's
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
the third installs from the terminal (`--slot a` / `--slot b` chooses the slot). Install and uninstall in the terminal
show the safety warnings and the disclaimer first and go on only after "yes"; `--accept-warnings` confirms them without
asking (for scripts). Other commands without a window: `--cli uninstall`, `--cli logs`, `--cli credits`, `--cli watch`
(Watch after restart), `--cli rescue` (Emergency: switch package off), `--cli reboot` (reboots the head unit over SSH
with `nbt_reset`; without a password, or before `nbt_reset` is installed, straight through the car's gateway). The
`payload/` folder must be next to the script.

## For developers

- `python installer/make_payload.py [version]` collects the build's files into `installer/payload/`, with
  `manifest.json` (SHA-256 per file): `slot/` the files of a slot (target `{slot}/<name>`), `plugin/` the loader and
  the manifest, `rt/` the files both slots share. The folder is not checked in.
- The package version, which the installer writes into the slot (`version`) and Settings > About shows, is named as
  the GitHub builds name it: `2026.12.07.17-b345a1ff` there (UTC date, run number, 8 characters of the commit),
  `2026.12.07-b345a1ff` from a build here; then `+CLEAN` when the working tree had no change and the commit is on
  GitHub, else `+DIRTY` (modified or new files, or commits not pushed yet). `make_payload.py` without a version
  makes it so; `build_all.py` makes it before it builds.
- `installer/build_windows.ps1` builds the Windows .exe, `installer/build_mac.sh` the app on a Mac.
- For tests in a QNX VM there are hidden options `--key <ssh-key>` and `--root <test folder>`, which install below a
  test folder instead of the system.
