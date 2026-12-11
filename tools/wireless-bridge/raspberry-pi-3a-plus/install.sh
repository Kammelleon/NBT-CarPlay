#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
#
# Sets up a Raspberry Pi 3 A+ as the bridge board for wireless CarPlay (README.md next to it), from this folder and
# ../common: keeps the home Wi-Fi connection for nbt-pi-mode, backs up cmdline.txt, config.txt and Bluetooth's
# main.conf once, installs the scripts and services, makes Bluetooth a car without its audio plugins, starts the USB
# gadget, adds the bridge br0 (usb0 + the 5 GHz access point) and starts nbt-pi-mode. Run it on bench power, with
# the USB cable out. Safe to run again.
#   sudo bash install.sh
set -euo pipefail
export LC_ALL=C
cd "$(dirname "$0")"
grep -aq 'Raspberry Pi 3 Model A Plus' /proc/device-tree/model
for t in nmcli rfkill bluetoothctl sdptool avahi-daemon avahi-publish avahi-browse dnsmasq; do command -v "$t" >/dev/null; done
python3 -c 'import dbus, socket; assert socket.BTPROTO_RFCOMM'
if systemctl is-active --quiet nbt-bridge.service; then
    echo 'Run the installer on bench power after the CarPlay bridge has stopped.' >&2
    exit 1
fi
modinfo usb_f_ncm >/dev/null
test -e /sys/class/udc/3f980000.usb
grep -qx 'dtoverlay=dwc2,dr_mode=peripheral' /boot/firmware/config.txt
install -d -m 700 /var/lib/nbt-pi
if [ ! -s /var/lib/nbt-pi/home.uuid ]; then
    home_uuid=$(nmcli -g GENERAL.CON-UUID device show wlan0)
    test "$(nmcli -g 802-11-wireless.mode con show uuid "$home_uuid")" = infrastructure
    echo "$home_uuid" > /var/lib/nbt-pi/home.uuid
fi
backup=/var/backups/nbt-pi-before-bridge
if [ ! -d "$backup" ]; then
    stage=$(mktemp -d "${backup}.XXXXXX")
    trap 'rm -f -- "$stage"/{cmdline.txt,config.txt,main.conf}; rmdir -- "$stage" 2>/dev/null || true' EXIT
    cp -a /boot/firmware/{cmdline,config}.txt /etc/bluetooth/main.conf "$stage/"
    for file in cmdline.txt config.txt main.conf; do test -s "$stage/$file"; done
    mv -T -- "$stage" "$backup"
    trap - EXIT
fi
for file in cmdline.txt config.txt main.conf; do
    test -s "$backup/$file" || { echo "Incomplete original backup: $backup/$file" >&2; exit 1; }
done
for script in nbt-gadget.sh nbt-bt-up.sh nbt-pi-mode.sh ../common/nbt-bridge.py; do
    install -m 755 "$script" /usr/local/sbin/
done
install -m 644 ../common/nbt-{bridge,gadget}.service nbt-pi-mode.service /etc/systemd/system/
install -d /etc/systemd/system/bluetooth.service.d /etc/wireplumber/wireplumber.conf.d
cat > /etc/systemd/system/bluetooth.service.d/nbt-compat.conf <<'EOF'
[Service]
ExecStart=
ExecStart=/usr/libexec/bluetooth/bluetoothd --compat --noplugin=a2dp,avrcp
EOF
cat > /etc/wireplumber/wireplumber.conf.d/80-nbt-bluetooth.conf <<'EOF'
wireplumber.profiles = { main = { monitor.bluez = disabled, monitor.bluez-midi = disabled } }
EOF
sed -i -e '/^\(Class\|DiscoverableTimeout\|PairableTimeout\) *=/d' -e '/^\[General\]/a Class = 0x200420\nDiscoverableTimeout = 0\nPairableTimeout = 0' /etc/bluetooth/main.conf
systemctl daemon-reload
systemctl restart bluetooth
systemctl start avahi-daemon
systemctl enable bluetooth avahi-daemon
/usr/local/sbin/nbt-bt-up.sh
bluetoothctl system-alias 'BMW NBT'

# The gadget and upstream receiver agree on these addresses and on USB VID:PID.
python3 - <<'PY'
from pathlib import Path
import os
p = Path('/boot/firmware/cmdline.txt')
s = p.read_text()
if len(s.splitlines()) != 1:
    raise SystemExit('Expected one cmdline')
old = 'modules-load=dwc2,g_serial'
if old in s.split():
    tmp = p.with_name('cmdline.nbt-new')
    tmp.write_text(s.replace(old, 'modules-load=dwc2'))
    os.replace(tmp, p)
elif 'modules-load=dwc2' not in s.split():
    raise SystemExit('Unexpected module list')
PY
sync
if [ -d /sys/module/g_serial ]; then modprobe -r g_serial; fi
systemctl enable --now nbt-gadget.service
test "$(cat /sys/kernel/config/usb_gadget/nbt/UDC)" = 3f980000.usb
test -d /sys/class/net/usb0
cat > /etc/udev/rules.d/90-nbt-usb0.rules <<'EOF'
SUBSYSTEM=="net", KERNEL=="usb0", ENV{NM_UNMANAGED}="0"
EOF
udevadm control --reload
cat > /etc/NetworkManager/conf.d/85-nbt-usb0.conf <<'EOF'
[device-nbt-usb0]
match-device=interface-name:usb0
ignore-carrier=yes
managed=1
EOF
nmcli general reload conf
nmcli device set usb0 managed yes
if [ ! -f /etc/nbt-bridge.conf ]; then
    psk=$(openssl rand -hex 12)
    (umask 077; printf 'SSID=NBT-CarPlay\nPSK=%s\nCHANNEL=36\nSECURITY=2\nWLAN=wlan0\n' "$psk" > /etc/nbt-bridge.conf)
fi
if ! nmcli con show nbt-br >/dev/null 2>&1; then
    nmcli con add type bridge con-name nbt-br ifname br0 bridge.stp no bridge.multicast-snooping no bridge.mac-address 02:4E:42:54:00:03 ipv4.method shared ipv4.addresses 10.42.0.1/24 ipv6.method link-local connection.autoconnect yes
fi
if ! nmcli con show nbt-usb >/dev/null 2>&1; then
    nmcli con add type ethernet con-name nbt-usb ifname usb0 slave-type bridge master nbt-br connection.autoconnect yes
fi
python3 ./nbt-ap-profile.py
systemctl enable --now nbt-pi-mode.service
echo 'Reboot the Pi on bench power to run all installed versions before connecting USB-A.'
