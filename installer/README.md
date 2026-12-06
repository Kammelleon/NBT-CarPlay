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
3. Enter the IP address and the password, click **Install / Update**. The **Gateway** field (for **Restart system** on
   the iDrive page) can stay empty: the installer then looks up the car's gateway itself, or keeps the one already
   stored. **Search** fills the field from the car; an address typed in replaces the stored one. If nothing is found,
   the log says so and the page answers "Gateway not reachable": type the gateway's IP address (shown e.g. by ISTA or
   E-Sys) into the field and install again.
4. Restart iDrive.
5. Plug in the phone: it comes up by itself at the first connection after the car starts; later hold BACK.

**Update:** run the installer of the new release the same way; settings are kept. **Uninstall** removes exactly the
two installed folders. **Save diagnostic logs** downloads the logs as a zip, e.g. for a bug report.

## Slots and the USB stick

The NBT keeps two complete versions, **slot A** and **slot B**. An install goes into the slot that is not running, so
the version you had stays next to it; the **Slot** field (`--slot a` / `--slot b` on the command line) chooses one,
e.g. to keep a version you trust in A and try new ones in B. The new slot is used from the next start of iDrive.
iDrive's **Settings > About** shows which slot runs and the version in each, and switches with **Reboot and use slot
A / B**.

A slot whose start did not run 2 minutes (iDrive or the head unit went down) is taken for broken and not started
again: the other slot is started instead, or nothing when that one is empty or broken too. About shows it. Choosing a
slot again (About, the stick, installing into it) gives it another try. Reboots through the page, the installer and
`nbt_reset` do not count; resetting the head unit by hand within 2 minutes of iDrive's start does.

If iDrive does not come up properly, a **USB stick** (FAT32) switches things without a laptop: a text file
`nbt-aa.txt` at its root, whose first word is

| Word | Effect |
|---|---|
| `disable` | nothing of this project is loaded (no page, no service), until `normal` or an install |
| `slot-a` / `slot-b` | that slot from now on, its broken mark cleared |
| `normal` | switched on again, both broken marks cleared, the slot kept |

Plug it into the car's USB port and restart iDrive. Each version of the file is applied once (a stick left in the car
does not undo a later choice in About), and the stick is only read. Not tried in the car yet: whether the NBT has
mounted the stick (`/fs/usb0`) by the time iDrive loads the plugin; if not, it applies at the restart after.

## What is written to the NBT

| Folder | Content |
|---|---|
| `/var/opt/hmi/data/rw/NbtAndroidAutoRT/` | Settings files, CarPlay pairing (`carplay/`), the gateway address, `logs/`, `snapshots/`, the slot file `slot`, and the two slots `slot-a/` and `slot-b/`: each a complete version (the iDrive plugin and its pages, `boot.sh`, the programs, the certificates) |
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
the third installs from the terminal (`--gateway <ip>` sets the gateway address, otherwise it is searched;
`--slot a` / `--slot b` the slot);
`--cli reboot` reboots the head unit (`nbt_reset` through the gateway, as "Restart system"). The `payload/` folder must be next to the script.

## For developers

- `python installer/make_payload.py [version]` collects the build's files into `installer/payload/`, with
  `manifest.json` (SHA-256 per file): `slot/` the files of a slot (target `{slot}/<name>`), `plugin/` the loader and
  the manifest, `rt/` the files both slots share. The folder is not checked in.
- `installer/build_windows.ps1` builds the Windows .exe, `installer/build_mac.sh` the app on a Mac.
- For tests in a QNX VM there are hidden options `--key <ssh-key>` and `--root <test folder>`, which install below a
  test folder instead of the system.
