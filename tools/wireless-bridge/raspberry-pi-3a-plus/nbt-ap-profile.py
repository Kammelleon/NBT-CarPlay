#!/usr/bin/python3
# SPDX-License-Identifier: GPL-3.0-only
"""Synchronize the saved NetworkManager hotspot using the relay's config parser."""
from pathlib import Path
import re
import runpy
import uuid

import dbus


def sync_ap(config):
    wireless = '802-11-wireless'
    security = wireless + '-security'
    if config['WLAN'] != 'wlan0' or config['SECURITY'] != '2':
        raise SystemExit('This Pi setup requires wlan0 and WPA2.')
    ssid = config['SSID'].encode()
    psk = config['PSK']
    if not 1 <= len(ssid) <= 32 or not (8 <= len(psk.encode()) <= 63 or re.fullmatch('[0-9a-fA-F]{64}', psk)):
        raise SystemExit('Invalid hotspot SSID or WPA2 key length.')
    channel = int(config['CHANNEL'])
    if not 32 <= channel <= 177:
        raise SystemExit('Expected a 5 GHz access point channel.')
    bus = dbus.SystemBus()
    nm = 'org.freedesktop.NetworkManager'
    settings = dbus.Interface(bus.get_object(nm, '/org/freedesktop/NetworkManager/Settings'), nm + '.Settings')
    matches = []
    for path in settings.ListConnections():
        profile = dbus.Interface(bus.get_object(nm, path), nm + '.Settings.Connection')
        data = profile.GetSettings()
        if data['connection']['id'] == 'nbt-ap':
            matches.append((profile, data))
    if len(matches) > 1:
        raise SystemExit('More than one nbt-ap profile.')
    if matches:
        profile, data = matches[0]
        if (data['connection'].get('interface-name') != 'wlan0' or data[wireless].get('mode') != 'ap'
                or data[security].get('key-mgmt') != 'wpa-psk'):
            raise SystemExit('Unexpected nbt-ap profile type.')
        secrets = profile.GetSecrets(security)
        if (bytes(data[wireless]['ssid']) == ssid and data[wireless].get('channel') == channel
                and secrets.get(security, {}).get('psk') == psk):
            return
        data[security].update(secrets.get(security, {}))
    else:
        data = {'connection': {'id': 'nbt-ap', 'uuid': str(uuid.uuid4()), 'type': wireless,
                               'interface-name': 'wlan0', 'master': 'br0', 'slave-type': 'bridge',
                               'autoconnect': dbus.Boolean(False)},
                wireless: {'mode': 'ap', 'band': 'a'},
                security: {'key-mgmt': 'wpa-psk', 'proto': ['rsn'], 'pairwise': ['ccmp'], 'group': ['ccmp']}}
    data[wireless]['ssid'] = dbus.ByteArray(ssid)
    data[wireless]['channel'] = dbus.UInt32(channel)
    data[security]['psk'] = psk
    if matches:
        profile.Update(data)
    else:
        settings.AddConnection(data)


if __name__ == '__main__':
    relay = runpy.run_path(str(Path(__file__).resolve().parent.parent / 'common' / 'nbt-bridge.py'))
    sync_ap(relay['conf']())
