#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
#
# Before nbt-bridge on the Raspberry Pi 3 A+: Raspberry Pi OS owns the Broadcom controller and its UART.
set -eu
rfkill unblock bluetooth
if [ "${1:-}" = --force ]; then
    bluetoothctl power off >/dev/null || true
    sleep 1
fi
for n in $(seq 1 15); do
    if timeout 4 bluetoothctl show | grep -q '^Controller'; then
        timeout 6 bluetoothctl power on >/dev/null && exit 0
    fi
    sleep 1
done
echo 'Bluetooth controller unavailable' >&2
exit 1
