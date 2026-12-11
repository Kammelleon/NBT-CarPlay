# Wireless CarPlay bridge board

A small Linux board on the NBT's USB port takes the iPhone's Bluetooth and Wi-Fi, so CarPlay runs without a cable.
How a session goes: [docs/WIRELESS-BRIDGE.md](../../docs/WIRELESS-BRIDGE.md).

| Folder | What is in it |
|---|---|
| [common/](common/) | the relay `nbt-bridge.py` and its two services, the same on every board |
| [radxa-zero-3w/](radxa-zero-3w/) | Radxa ZERO 3W: setup, USB gadget, network, Bluetooth ([guide](../../docs/WIRELESS-BRIDGE.md#setting-up-the-board)) |
| [raspberry-pi-3a-plus/](raspberry-pi-3a-plus/) | Raspberry Pi 3 A+: install, USB gadget, Bluetooth, home / car mode ([guide](raspberry-pi-3a-plus/README.md)) |

Copy `common/` and the folder of your board to the board, side by side, with LF line ends. Each board's installer
takes the shared files from `../common`.
