#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Valentin Radu
#
# Raspberry Pi 3 A+ as a USB network device (CDC NCM) on its USB-A port (DWC2 in peripheral mode, an A-to-A cable
# to the NBT), for the wireless CarPlay bridge (README.md next to it). nbt_carplay --wireless on the NBT opens it
# (1d6b:0104), as with the Radxa board.
# Started at boot by nbt-gadget.service.
set -e
G=/sys/kernel/config/usb_gadget/nbt
UDC=3f980000.usb
for n in $(seq 1 30); do
    [ -e "/sys/class/udc/$UDC" ] && break
    sleep 1
done
[ -e "/sys/class/udc/$UDC" ] || { echo 'Pi DWC2 controller missing' >&2; exit 1; }

modprobe libcomposite
mountpoint -q /sys/kernel/config || mount -t configfs none /sys/kernel/config
[ "$(cat "$G/UDC" 2>/dev/null || true)" = "$UDC" ] && exit 0

mkdir -p "$G"
cd "$G"
echo 0x1d6b > idVendor      # Linux Foundation
echo 0x0104 > idProduct     # Multifunction Composite Gadget
echo 0x0100 > bcdDevice
echo 0x0200 > bcdUSB
mkdir -p strings/0x409
echo "Raspberry Pi" > strings/0x409/manufacturer
echo "NBT wireless bridge" > strings/0x409/product
echo "0001" > strings/0x409/serialnumber

mkdir -p configs/c.1/strings/0x409
echo "NCM" > configs/c.1/strings/0x409/configuration
echo 500 > configs/c.1/MaxPower

mkdir -p functions/ncm.usb0
fn=functions/ncm.usb0
link=configs/c.1/ncm.usb0
if [ -L "$link" ] && [ "$(readlink -f "$link")" != "$G/$fn" ]; then
    echo "Unexpected NCM function link: $link" >&2
    exit 1
fi
set_mac() {
    # ConfigFS may include a NUL and rejects writes after the function is linked.
    [ "$(tr -d '\000' < "$fn/$1")" = "$2" ] && return 0
    if [ -L "$link" ]; then
        echo "Linked NCM function has an unexpected $1" >&2
        return 1
    fi
    echo "$2" > "$fn/$1"
}
set_mac host_addr 02:4e:42:54:00:01
set_mac dev_addr 02:4e:42:54:00:02
[ -L "$link" ] || ln -s "$G/$fn" "$link"

echo "$UDC" > UDC
echo "nbt-gadget: NCM on $UDC"
