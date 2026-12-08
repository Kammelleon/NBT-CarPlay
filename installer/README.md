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
a zip, e.g. for a bug report. **Credits / licenses** shows who wrote what and under which license.

**Restart NBT** sends the reset from the laptop straight to the car's gateway (UDS hard reset of the head unit through
port 6801, as `nbt_reset` does on the head unit); it needs no login and nothing installed.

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
`--cli logs`, `--cli restart` (Restart NBT), `--cli credits`. The `payload/` folder must be next to the script.

## For developers

- `python installer/make_payload.py [version]` collects the build's files into `installer/payload/`, with
  `manifest.json` (SHA-256 per file). The folder is not checked in.
- `installer/build_windows.ps1` builds the Windows .exe, `installer/build_mac.sh` the app on a Mac.
- For tests in a QNX VM there are hidden options `--key <ssh-key>` and `--root <test folder>`, which install below a
  test folder instead of the system.
