#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
#
# Activate the car access point when a USB host configures the NCM gadget.
set -eu
export LC_ALL=C
home_uuid=$(cat /var/lib/nbt-pi/home.uuid)
state_file=/sys/class/udc/3f980000.usb/state

car() {
    if [ "$(nmcli -g GENERAL.CONNECTION dev show br0 2>/dev/null)" != nbt-br ]; then
        nmcli -w 20 con up nbt-br >/dev/null || return 1
    fi
    if [ "$(nmcli -g GENERAL.CONNECTION dev show usb0 2>/dev/null)" != nbt-usb ]; then
        nmcli -w 15 con up nbt-usb >/dev/null || return 1
    fi
    if [ "$(nmcli -g GENERAL.CONNECTION dev show wlan0)" != nbt-ap ]; then
        nmcli -w 25 con up nbt-ap >/dev/null || return 1
    fi
    systemctl is-active --quiet nbt-bridge.service || systemctl start nbt-bridge.service
}

home() {
    systemctl stop nbt-bridge.service || return 1
    timeout 6 bluetoothctl discoverable off >/dev/null 2>&1 || true
    timeout 6 bluetoothctl pairable off >/dev/null 2>&1 || true
    if [ "$(nmcli -g GENERAL.CONNECTION dev show wlan0)" = nbt-ap ]; then
        nmcli -w 8 con down nbt-ap >/dev/null || true
    fi
    if [ "$(nmcli -g GENERAL.CON-UUID dev show wlan0)" != "$home_uuid" ]; then
        nmcli -w 25 con up uuid "$home_uuid" >/dev/null || return 1
    fi
}

exec 9>/run/nbt-pi-mode.lock
case "${1:-watch}" in
    car|home)
        if systemctl is-active --quiet nbt-pi-mode.service; then
            echo 'Stop nbt-pi-mode.service before forcing a mode. Start it again to resume automatic selection.' >&2
            exit 1
        fi
        flock -w 90 9 || exit 1
        "$1"
        exit ;;
    watch) flock -x 9 ;;
    *) exit 2 ;;
esac
applied=
absent=0
check_in=0
while :; do
    state=$(cat "$state_file" 2>/dev/null || true)
    case "$state" in
        configured)
            absent=0
            target=car ;;
        'not attached')
            [ "$absent" -ge 5 ] || absent=$((absent + 1))
            target=
            if [ "$absent" -ge 5 ]; then target=home; fi ;;
        *)
            # Suspension, enumeration and an unreadable UDC are not detachment.
            absent=0
            target= ;;
    esac
    if [ -n "$target" ]; then
        if [ "$target" != "$applied" ] || [ "$check_in" -eq 0 ]; then
            if [ "$target" = car ]; then
                if car; then applied=car; else applied=; fi
            elif [ "$applied" != home ] || systemctl is-active --quiet nbt-bridge.service ||
                 [ "$(nmcli -g GENERAL.CON-UUID dev show wlan0)" != "$home_uuid" ]; then
                if home; then applied=home; else applied=; fi
            fi
            check_in=5
            if [ -z "$applied" ]; then
                echo "Could not activate $target, will retry." >&2
                sleep 5
            fi
        else
            check_in=$((check_in - 1))
        fi
    fi
    sleep 2
done
