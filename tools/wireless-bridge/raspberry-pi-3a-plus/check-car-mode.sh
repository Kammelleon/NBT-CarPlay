#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
#
# Bench check of the car mode, with the USB cable out: stops nbt-pi-mode, switches to the car mode for 9 seconds,
# writes the network, bridge, Bluetooth, relay and power state to /run/nbt-pi-probe.log, then starts nbt-pi-mode
# again and waits until it has gone back to the home Wi-Fi by itself.
#   sudo bash check-car-mode.sh
set -eu
export LC_ALL=C
test "$(cat /sys/class/udc/3f980000.usb/state)" = 'not attached'
systemctl is-active --quiet nbt-pi-mode.service
exec 8>/run/nbt-pi-probe.lock
flock -n 8 || exit 1
exec > /run/nbt-pi-probe.log 2>&1
timer="nbt-pi-probe-resume-$$"
systemd-run --quiet --unit="$timer" --on-active=120s /usr/bin/systemctl start nbt-pi-mode.service
finish() {
  # With USB detached, the watcher itself must detect the stale AP and restore Wi-Fi.
  systemctl start nbt-pi-mode.service || return 1
  for ((i=0; i<35; i++)); do
      if [ "$(nmcli -g GENERAL.CON-UUID dev show wlan0)" = "$(cat /var/lib/nbt-pi/home.uuid)" ] &&
         ! systemctl is-active --quiet nbt-bridge.service; then
          echo 'Automatic return to home Wi-Fi confirmed.'
          systemctl stop "$timer.timer"
          return 0
      fi
      sleep 2
  done
  echo 'Automatic return to home Wi-Fi timed out.' >&2
  return 1
}
trap 'rc=$?; finish || rc=1; exit "$rc"' EXIT
systemctl stop nbt-pi-mode.service
/usr/local/sbin/nbt-pi-mode.sh car || exit 1
sleep 9
nmcli -t -f DEVICE,TYPE,STATE,CONNECTION dev status
iw dev wlan0 info | grep -E 'ssid|type |channel '
ip -br addr show br0
bridge link show
systemctl is-active nbt-bridge.service
bluetoothctl show | grep -E 'Controller|Alias:|Powered:|Discoverable:|Pairable:'
sdptool browse local | grep -Ei 'apple|carplay|iap2|deca|d31f'
journalctl -b -u nbt-bridge --no-pager -n 15
vcgencmd get_throttled
