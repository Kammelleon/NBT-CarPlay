#!/usr/bin/env python3
"""NBT Android Auto installer.

Writes the Android Auto package (service + iDrive "CarPlay / Android Auto" entry under ConnectedDrive) to a BMW NBT head unit over
SSH. The user only enters the head unit's IP address and the root password (and, if the search does not find it, the
address of the car's gateway); nothing is stored on the computer.

What it changes on the head unit (and nothing else):
  /var/opt/hmi/data/rw/NbtAndroidAutoRT/        service binaries, certificates, boot.sh, restart.sh, vid.dpi, logs/,
                                                snapshots/ (written by the "restart" button)
  /var/opt/hmi/data/rw/Plugins/NbtAndroidAuto/  HMI plugin (menu entry)
Every file is written as <name>.tmp, read back and compared byte by byte, and only then renamed into place, so a
running HMI never sees a half-written file. Uninstall removes exactly these two directories. In memory only (gone at the
next reboot): boot.sh's link of the CarPlay call library for natp (/opt/speech/lib/liba2i_client.so), /fs/ram3, /dev/shmem.

Before anything changes on the head unit the user confirms the safety warnings and the disclaimer: in the window on its
first page, without it by typing "yes" (or --accept-warnings).

GUI:  python3 nbt_aa_installer.py
CLI:  python3 nbt_aa_installer.py --cli install|uninstall|logs|reboot [--host 169.254.199.99] [--gateway 169.254.x.x]
      [--accept-warnings]
Needs: Python 3.8+ with tkinter (GUI) and paramiko (pip install paramiko). The release builds bundle both.
"""
import argparse
import getpass
import hashlib
import io
import ipaddress
import json
import locale
import os
import queue
import socket
import struct
import sys
import threading
import time
import zipfile
from pathlib import Path

try:
    import paramiko
except ImportError:  # shown nicely by the GUI / CLI below
    paramiko = None

APP_NAME = 'NBT Android Auto Installer'
DEFAULT_HOST = '169.254.199.99'
RT_DIR = '/var/opt/hmi/data/rw/NbtAndroidAutoRT'
PLUGIN_DIR = '/var/opt/hmi/data/rw/Plugins/NbtAndroidAuto'


def payload_dir():
    base = Path(getattr(sys, '_MEIPASS', Path(__file__).resolve().parent))
    return base / 'payload'


# --------------------------------------------------------------------------------------------------------------------
# texts
def _is_german():
    names = [os.environ.get(k, '') for k in ('LC_ALL', 'LC_MESSAGES', 'LANG')]
    try:
        names.append(locale.getlocale()[0] or '')
    except ValueError:
        pass
    if sys.platform == 'win32':
        try:
            import ctypes
            if ctypes.windll.kernel32.GetUserDefaultUILanguage() & 0x3ff == 0x07:
                return True
        except Exception:
            pass
    return any(n.lower().startswith(('de', 'german')) for n in names)


GERMAN = _is_german()
T = {
    'host': ('IP-Adresse des NBT', 'NBT IP address'),
    'port': ('Port', 'Port'),
    'user': ('Benutzer', 'User'),
    'password': ('Passwort', 'Password'),
    'install': ('Installieren / Aktualisieren', 'Install / Update'),
    'uninstall': ('Deinstallieren', 'Uninstall'),
    'logs': ('Diagnose-Logs speichern', 'Save diagnostic logs'),
    'intro': ('Laptop per Ethernet (ENET) mit dem Auto verbinden, Zuendung an, IP und root-Passwort eingeben.',
              'Connect the laptop to the car via Ethernet (ENET), ignition on, enter IP and root password.'),
    'confirm_uninstall': ('Android Auto wirklich vom NBT entfernen?', 'Really remove Android Auto from the NBT?'),
    'done_install': ('Fertig. Jetzt das iDrive neu starten (Ein/Aus-Knopf ca. 30 s halten). Danach: ConnectedDrive -> '
                     'CarPlay / Android Auto.',
                     'Done. Now restart iDrive (hold the power button for about 30 s). Then: ConnectedDrive -> '
                     'CarPlay / Android Auto.'),
    'done_uninstall': ('Entfernt. Nach dem naechsten iDrive-Neustart ist der Menuepunkt weg.',
                       'Removed. The menu entry is gone after the next iDrive restart.'),
    'busy': ('Bitte warten ...', 'Please wait ...'),
    'rebooting': ('Starte die Head Unit neu (nbt_reset ueber das Gateway) ...',
                  'Rebooting the head unit (nbt_reset through the gateway) ...'),
    'rebooted': ('Die Head Unit startet neu.', 'The head unit is rebooting.'),
    'gateway_found': ('Gateway des Autos gefunden und gespeichert (fuer "System neu starten"): %s',
                      'Found and stored the gateway of the car (for "Restart system"): %s'),
    'gateway_missing': ('Gateway des Autos nicht gefunden: "System neu starten" auf der Seite geht erst, wenn seine '
                        'IP-Adresse eingetragen ist. Dazu die Adresse oben ins Feld "Gateway" schreiben (zeigen z. B. '
                        'ISTA oder E-Sys an) und noch einmal installieren.',
                        'The gateway of the car was not found: "Restart system" on the page only works once its IP '
                        'address is set. Enter it in the "Gateway" field above (shown e.g. by ISTA or E-Sys) and '
                        'install again.'),
    'gateway': ('Gateway (fuer "System neu starten")', 'Gateway (for "Restart system")'),
    'gateway_search': ('Suchen', 'Search'),
    'gateway_searching': ('Suche das Gateway des Autos ...', 'Searching for the gateway of the car ...'),
    'gateway_search_found': ('Gateway gefunden: %s', 'Gateway found: %s'),
    'gateway_search_none': ('Kein Gateway gefunden. Ist das Kabel am Auto und die Zuendung an? Die Adresse kann auch '
                            'von Hand eingetragen werden.',
                            'No gateway found. Is the cable in the car and the ignition on? The address can also be '
                            'entered by hand.'),
    'gateway_bad': ('Die Gateway-Adresse ist keine IPv4-Adresse: %s', 'The gateway address is not an IPv4 address: %s'),
    'gateway_stored': ('Gateway gespeichert (fuer "System neu starten"): %s', 'Stored the gateway (for "Restart system"): %s'),
    'no_paramiko': ('Das Python-Paket "paramiko" fehlt: pip install paramiko',
                    'The Python package "paramiko" is missing: pip install paramiko'),
    'error': ('Fehler', 'Error'),
    'consent_title': ('Bitte vor dem Fortfahren lesen', 'Please read before you continue'),
    'consent_intro': ('Experimentelle Software, die die Head Unit des Fahrzeugs veraendert. Installation oder Nutzung '
                      'koennen die Head Unit unbrauchbar machen, unerwartete Neustarts verursachen oder Kamera, '
                      'Parkassistent und andere Funktionen beeintraechtigen. Der vollstaendige Haftungsausschluss '
                      '(englisch):',
                      'Experimental software that modifies the vehicle\'s head unit. Installation or use may cause an '
                      'inoperable head unit, unexpected restarts, or loss of camera, parking-assistance and other '
                      'functionality. The full disclaimer:'),
    'consent_read': ('Ich habe die Sicherheitshinweise und den Haftungsausschluss gelesen und verstehe, dass diese '
                     'experimentelle Software die Head Unit beschaedigen oder Fahrzeugfunktionen beeintraechtigen kann.',
                     'I have read the safety warnings and the disclaimer and understand that this experimental '
                     'software may damage the head unit or affect vehicle functions.'),
    'consent_risk': ('Ich installiere und nutze sie auf eigenes Risiko, wie im Haftungsausschluss beschrieben.',
                     'I install and use it at my own risk, as described in the disclaimer.'),
    'consent_continue': ('Weiter', 'Continue'),
    'consent_quit': ('Beenden', 'Quit'),
    'consent_cli': ('"yes" eingeben, wenn beides zutrifft (oder mit --accept-warnings starten): ',
                    'Type "yes" if both apply (or start with --accept-warnings): '),
    'consent_refused': ('Abgebrochen: die Hinweise wurden nicht bestaetigt.',
                        'Cancelled: the warnings were not confirmed.'),
    'consent_given': ('Sicherheitshinweise und Haftungsausschluss bestaetigt.',
                      'Safety warnings and disclaimer confirmed.'),
}

# Shown before anything else in the window, and before install / uninstall without it. The same text as the section
# "Disclaimer and limitation of liability" of the repository's README.md: change both together.
DISCLAIMER = '''\
Unofficial, experimental project. NBT-CarPlay is an independent, non-commercial hobby project. It is not affiliated \
with, authorised by, sponsored by or endorsed by BMW AG, Harman, Apple Inc. or Google LLC. BMW, iDrive, CarPlay and \
Android Auto are trademarks of their respective owners. References to these names identify the systems with which the \
project is intended to interact and do not imply official approval.

For the purposes of this notice, "Software" includes the project's source code, binaries, installers, scripts, \
configuration files and accompanying documentation.

No warranty. To the maximum extent permitted by applicable law, the Software is provided "AS IS" and "AS AVAILABLE", \
without warranties or conditions of any kind, whether express, implied or statutory, including merchantability, \
fitness for a particular purpose and non-infringement. No assurance is given that the Software is error-free, secure, \
reliable or compatible with any particular vehicle, head unit, firmware version, phone or other equipment, or that it \
will remain compatible after updates.

Installation and use at your own risk. Obtaining root access and installing, updating, configuring or removing the \
Software may modify the head unit beyond its original configuration. These modifications may cause instability, \
crashes, loss of functionality, data loss, security vulnerabilities or permanent damage, including an inoperable \
("bricked") head unit. They may also interfere with other vehicle functions, including the reversing camera, park \
distance control, displays and audible alerts.

Diagnosis, recovery, reprogramming, repair or replacement may require specialist assistance and involve substantial \
costs. Modifications may also affect manufacturer warranty coverage or eligibility for manufacturer-supported service, \
subject to applicable law and the relevant warranty terms.

You are responsible for deciding whether to install and use the Software and for taking appropriate precautions for \
your particular setup, including backups where available. Installation and use are at your own risk to the extent \
permitted by applicable law.

Limitation of liability. Subject to the mandatory legal protections below and to the maximum extent permitted by \
applicable law, the authors, maintainers, contributors and copyright holders of this project and its upstream \
components shall not be liable to you for any claim, damage, loss or expense arising out of or relating to the \
Software, its installation, updating, configuration, removal, use or inability to be used, or reliance on its \
documentation.

This limitation includes direct, indirect, incidental, special and consequential losses; damage to a vehicle, head \
unit, phone or other property; diagnosis, recovery, repair, replacement, reprogramming and towing costs; loss of use; \
and loss or corruption of data. It applies regardless of the legal basis of the claim, including contract, tort \
(including negligence) or otherwise, even if the possibility of such damage has been advised.

Safety guidance. Perform installation, updates, configuration and initial testing only while the vehicle is safely \
parked. Camera images, displays and parking alerts may be unavailable, delayed or incorrect. Never rely solely on \
them: check your surroundings directly and use appropriate precautions when manoeuvring. Do not operate your phone or \
configure the Software while driving. If a modification affects safe vehicle operation, have the problem addressed \
before driving.

Legal compliance and third-party terms. You are responsible for ensuring that your installation and use comply with \
applicable laws and any third-party terms that apply to you. This notice does not grant permission to use third-party \
proprietary software, services or trademarks beyond the rights otherwise available to you.

No commitment to support. Unless required by applicable law or expressly agreed in writing, no author, maintainer or \
contributor undertakes to provide support, maintenance, security fixes, bug fixes, updates or continued compatibility.

Mandatory legal protections. Nothing in this notice excludes or limits liability for fraud or intentional misconduct, \
or any other liability that cannot lawfully be excluded or limited. This includes liability for gross negligence or \
death or personal injury where applicable law prohibits its exclusion or limitation. Nothing in this notice waives any \
non-waivable statutory rights.

Applicable licences. The Software and its components remain subject to their respective licences and third-party \
notices. This notice supplements those licences; it does not replace them or impose additional restrictions on the \
rights they grant. If there is a conflict, the applicable licence governs the relevant component.
'''


def tr(key):
    return T[key][0 if GERMAN else 1]


class InstallError(Exception):
    pass


# --------------------------------------------------------------------------------------------------------------------
# SSH access (exec channels only: the NBT's sshd has no reliable SFTP)
class Nbt:
    def __init__(self, host, port, user, password=None, key_file=None, log=print):
        self.log = log
        self.client = paramiko.SSHClient()
        # Lay users cannot verify host keys; the link is a direct cable to the car. The fingerprint is logged.
        self.client.set_missing_host_key_policy(paramiko.AutoAddPolicy())
        try:
            pkey = paramiko.RSAKey.from_private_key_file(key_file) if key_file else None
            self.client.connect(host, port=port, username=user, password=password, pkey=pkey,
                                disabled_algorithms={'pubkeys': ['rsa-sha2-512', 'rsa-sha2-256']} if pkey else None,
                                look_for_keys=False, allow_agent=False, timeout=20, banner_timeout=60,
                                auth_timeout=60)
        except paramiko.AuthenticationException:
            raise InstallError('Login failed: wrong user or password.' if not GERMAN else
                               'Anmeldung fehlgeschlagen: Benutzer oder Passwort falsch.')
        except paramiko.SSHException as exc:
            if 'host key' in str(exc).lower():
                raise InstallError('The NBT only offers ssh-rsa host keys, which paramiko %s no longer supports. '
                                   'Use paramiko 3.x: pip install "paramiko>=3.4,<4"' % paramiko.__version__)
            raise InstallError('SSH error: %s' % exc)
        except (socket.timeout, OSError) as exc:
            raise InstallError(('No connection to %s:%d (%s). Cable, IP address and ignition?' if not GERMAN else
                                'Keine Verbindung zu %s:%d (%s). Kabel, IP-Adresse und Zuendung pruefen.')
                               % (host, port, exc))
        key = self.client.get_transport().get_remote_server_key()
        self.log('SSH %s@%s:%d  host key %s %s' % (user, host, port, key.get_name(),
                                                   hashlib.sha256(key.asbytes()).hexdigest()[:32]))
        self.client.get_transport().set_keepalive(15)

    def close(self):
        self.client.close()

    def run(self, command, stdin=b'', timeout=120, check=True):
        channel = self.client.get_transport().open_session(timeout=20)
        channel.settimeout(timeout)
        channel.exec_command(command)
        if stdin:
            view = memoryview(stdin)
            for offset in range(0, len(view), 32768):
                channel.sendall(view[offset:offset + 32768])
        channel.shutdown_write()
        out, err = bytearray(), bytearray()
        deadline = time.monotonic() + timeout
        while True:
            while channel.recv_ready():
                out.extend(channel.recv(65536))
            while channel.recv_stderr_ready():
                err.extend(channel.recv_stderr(65536))
            if channel.exit_status_ready() and not channel.recv_ready() and not channel.recv_stderr_ready():
                break
            if time.monotonic() > deadline:
                channel.close()
                raise InstallError('Timeout: ' + command)
            time.sleep(0.02)
        code = channel.recv_exit_status()
        channel.close()
        if check and code != 0:
            raise InstallError('Command failed (%d): %s\n%s' % (code, command, (err or out).decode('utf-8', 'replace')))
        return code, bytes(out), bytes(err)

    def put(self, data, target, mode):
        """Write data to target atomically: target.tmp, read back, compare, chmod, rename."""
        tmp = target + '.tmp'
        self.run("cat > '%s'" % tmp, stdin=data)
        _, back, _ = self.run("cat '%s'" % tmp)
        if back != data:
            self.run("rm -f '%s'" % tmp, check=False)
            raise InstallError('Read-back mismatch: ' + target)
        self.run("chmod %s '%s' && mv '%s' '%s'" % (mode, tmp, tmp, target))


# --------------------------------------------------------------------------------------------------------------------
def _crc_table():
    table = []
    for i in range(256):
        c = i << 24
        for _ in range(8):
            c = ((c << 1) ^ 0x04C11DB7) if c & 0x80000000 else (c << 1)
        table.append(c & 0xFFFFFFFF)
    return table


_CRC_TABLE = _crc_table()


def posix_cksum(data):
    """The POSIX cksum CRC (what `cksum` prints first): CRC-32/CKSUM over the data and its length."""
    crc = 0
    for b in data:
        crc = ((crc << 8) & 0xFFFFFFFF) ^ _CRC_TABLE[((crc >> 24) ^ b) & 0xFF]
    n = len(data)
    while n:
        crc = ((crc << 8) & 0xFFFFFFFF) ^ _CRC_TABLE[((crc >> 24) ^ (n & 0xFF)) & 0xFF]
        n >>= 8
    return (~crc) & 0xFFFFFFFF


def installed_sums(nbt, targets):
    """{target: (crc, size)} of the files already on the head unit, from one `cksum` call. Empty when the head unit has
    no cksum or its output is not the POSIX form: then every file is written, as before."""
    code, out, _ = nbt.run('cksum ' + ' '.join("'%s'" % t for t in targets) + ' 2>/dev/null', check=False)
    sums = {}
    for line in out.decode('utf-8', 'replace').splitlines():
        parts = line.split(None, 2)
        if len(parts) == 3 and parts[0].isdigit() and parts[1].isdigit():
            sums[parts[2]] = (int(parts[0]), int(parts[1]))
    return sums


def load_manifest():
    directory = payload_dir()
    manifest_path = directory / 'manifest.json'
    if not manifest_path.exists():
        raise InstallError('Payload missing: ' + str(manifest_path))
    manifest = json.loads(manifest_path.read_text(encoding='utf-8'))
    for entry in manifest['files']:
        data = (directory / entry['source']).read_bytes()
        if hashlib.sha256(data).hexdigest() != entry['sha256']:
            raise InstallError('Payload damaged: ' + entry['source'])
        entry['data'] = data
    return manifest


def preflight(nbt, log, root):
    code, out, _ = nbt.run('uname -s; uname -m; uname -r', check=False)
    info = out.decode('utf-8', 'replace').split()
    log('System: ' + ' '.join(info))
    if not info or info[0] != 'QNX':
        raise InstallError('This is not a QNX head unit (uname: %s).' % ' '.join(info))
    checks = [
        ("test -d '%s/var/opt/hmi/data/rw'" % root, 'HMI data directory /var/opt/hmi/data/rw', True),
        ("test -x '%s/opt/mm/bin/NmeCmdLine'" % root, 'Cinemo NmeCmdLine (video decoder)', True),
        ("test -f '%s/opt/mm/lib/cinemo/cinemo_classes.xml'" % root, 'Cinemo configuration', True),
        ("test -f '%s/opt/sys/lib/libsys_dsi_colibry.so.3'" % root, 'DSI library (iDrive controller)', False),
        ("test -e '%s/dev/DisplayManager:0'" % root, 'DisplayManager', False),
    ]
    for command, what, required in checks:
        ok = nbt.run(command, check=False)[0] == 0
        log(('  ok      ' if ok else ('  MISSING ' if required else '  warning ')) + what)
        if required and not ok:
            raise InstallError('Unsupported head unit: %s not found. Only the original NBT is supported.' % what)
    if nbt.run('test -d /opt/hmi/ID5/data/ro/Plugins/NbtAad -o -d /var/opt/hmi/data/rw/Plugins/NbtAad',
               check=False)[0] == 0:
        log('  warning another Android Auto solution (NbtAad) is installed - do not run both at once')
    probe = root + RT_DIR + '/.write-test'
    nbt.run("mkdir -p '%s' '%s'" % (root + RT_DIR, root + PLUGIN_DIR))
    if nbt.run("touch '%s' && rm -f '%s'" % (probe, probe), check=False)[0] != 0:
        raise InstallError('The HMI data directory is read-only.')


def find_gateway(nbt_host, timeout=3.0):
    """IP address of the car's gateway (ZGW), or None: HSFZ vehicle identification, a UDP broadcast to port 6811 on
    the ENET link. The page's "Restart system" sends its reset through the gateway, and the head unit cannot find it
    itself (it has no route to the broadcast address), so the installer asks from the laptop."""
    try:
        probe = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        probe.connect((nbt_host, 9))            # no packet is sent: only picks the interface towards the car
        local = probe.getsockname()[0]
        probe.close()
        sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    except OSError:
        return None
    try:
        sock.setsockopt(socket.SOL_SOCKET, socket.SO_BROADCAST, 1)
        sock.bind((local, 0))
        sock.sendto(struct.pack('>IH', 0, 0x0011),
                    ('169.254.255.255' if local.startswith('169.254.') else '255.255.255.255', 6811))
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            sock.settimeout(max(0.1, deadline - time.monotonic()))
            data, sender = sock.recvfrom(512)
            # the answer: u32 length, u16 control, then "DIAGADR..BMWMAC..BMWVIN.."
            if len(data) >= 6 and b'DIAGADR' in data and sender[0] != nbt_host:
                return sender[0]
    except OSError:                             # timeout, no route, blocked by a firewall
        pass
    finally:
        sock.close()
    return None


def install(nbt, log, root='', force=False, gateway=''):
    manifest = load_manifest()
    log('Package %s, %d files' % (manifest.get('version', '?'), len(manifest['files'])))
    preflight(nbt, log, root)
    nbt.run("chmod 700 '%s'" % (root + RT_DIR))
    # the manifest of the plugin goes last: the HMI must never see a half package
    files = sorted(manifest['files'], key=lambda e: e['target'].endswith('.manifest'))
    for directory in sorted({(root + e['target']).rsplit('/', 1)[0] for e in files}):
        nbt.run("mkdir -p '%s'" % directory)     # every target directory exists before the first write
    # files whose content is already on the head unit are not written again (same CRC and size as `cksum` reports;
    # --force writes everything)
    sums = {} if force else installed_sums(nbt, [root + e['target'] for e in files])
    skipped = 0
    for entry in files:
        target = root + entry['target']
        name = entry['target'].split('/')[-1]
        if sums.get(target) == (posix_cksum(entry['data']), len(entry['data'])):
            nbt.run("chmod %s '%s'" % (entry['mode'], target))
            log('  same  %-46s %8d bytes' % (name, len(entry['data'])))
            skipped += 1
            continue
        log('  write %-46s %8d bytes' % (name, len(entry['data'])))
        nbt.put(entry['data'], target, entry['mode'])
    log('  %d of %d files unchanged, not written again' % (skipped, len(files)))
    dpi = root + RT_DIR + '/vid.dpi'
    nbt.run("test -f '%s' || echo 100 > '%s'" % (dpi, dpi))
    nbt.run("rm -f '%s/disabled'" % (root + RT_DIR))
    if any(e['target'].endswith('/nbt_reset') for e in files) and not root:
        # an address the user gave wins (it also replaces a stored one); else a stored one stays; else the search
        gateway_file = RT_DIR + '/gateway'
        if gateway:
            nbt.put((gateway + '\n').encode('ascii'), gateway_file, '644')
            log(tr('gateway_stored') % gateway)
        elif nbt.run("test -s '%s'" % gateway_file, check=False)[0] != 0:
            gateway = find_gateway(nbt.client.get_transport().getpeername()[0])
            if gateway:
                nbt.put((gateway + '\n').encode('ascii'), gateway_file, '644')
                log(tr('gateway_found') % gateway)
            else:
                log(tr('gateway_missing'))
    nbt.run("echo '%s' > '%s/VERSION'" % (manifest.get('version', '?'), root + RT_DIR))
    _, out, _ = nbt.run("ls -l '%s' '%s'" % (root + RT_DIR, root + PLUGIN_DIR), check=False)
    log(out.decode('utf-8', 'replace').rstrip())
    log(tr('done_install'))


def uninstall(nbt, log, root=''):
    preflight_root = root + '/var/opt/hmi/data/rw'
    if nbt.run("test -d '%s'" % preflight_root, check=False)[0] != 0:
        raise InstallError('HMI data directory not found.')
    nbt.run("test -d '%s' && touch '%s/disabled'" % (root + RT_DIR, root + RT_DIR), check=False)
    if not root:
        log('  stopping the Android Auto service')
        nbt.run('slay -f -Q -s TERM native_service', check=False)
        nbt.run('slay -f -Q -s TERM nbt_cluster', check=False)     # hides its cluster graphics on exit
        time.sleep(3)
    for directory in (PLUGIN_DIR, RT_DIR):
        nbt.run("rm -r '%s'" % (root + directory), check=False)
        still = nbt.run("test -e '%s'" % (root + directory), check=False)[0] == 0
        log('  %s %s' % ('NOT removed' if still else 'removed', directory))
        if still:
            raise InstallError('Could not remove ' + directory)
    log(tr('done_uninstall'))


def save_logs(nbt, log, target_zip, root=''):
    sources = []
    for directory in (root + RT_DIR + '/logs', root + RT_DIR + '/logs.prev', root + RT_DIR + '/snapshots'):
        code, out, _ = nbt.run("ls '%s'" % directory, check=False)
        if code == 0:
            sources += [directory + '/' + name for name in out.decode('utf-8', 'replace').split()]
    sources += ['/fs/ram3/nbt-aa-plugin.log', '/fs/ram3/nbt-aa-boot.log', '/fs/ram3/nbt-aa-state', '/fs/ram3/nbt-cluster.log',
                '/fs/ram3/nbt-aa-native/native.log',
                root + RT_DIR + '/VERSION', root + RT_DIR + '/vid.dpi']
    count = 0
    with zipfile.ZipFile(target_zip, 'w', zipfile.ZIP_DEFLATED) as archive:
        for path in sources:
            code, data, _ = nbt.run("cat '%s'" % path, check=False)
            if code == 0:
                archive.writestr(path.lstrip('/'), data)
                count += 1
        _, data, _ = nbt.run('uname -a; ls -l %s %s; pidin 2>&1 | grep -e native_service -e nbt_ -e NmeCmdLine'
                             % (root + RT_DIR, root + PLUGIN_DIR), check=False)
        archive.writestr('overview.txt', data)
    log('%d files saved: %s' % (count, target_zip))


def reboot(nbt, log):
    """Reboot the head unit as the page's "Restart system" does: nbt_reset (UDS 11 01 through the car's gateway, the
    address from the package's gateway file). QNX's "shutdown -S reboot" crashed the HMI instead (car 2026-11-30).
    The SSH connection ends with the reboot, so a closed channel counts as done; an exit code as failure (127 no
    nbt_reset, 1 gateway not reachable, 2 reset refused, 3 no answer)."""
    log(tr('rebooting'))
    transport = nbt.client.get_transport()
    channel = transport.open_session(timeout=20)
    channel.exec_command("R='%s'; test -x $R/nbt_reset || exit 127; LD_LIBRARY_PATH=/opt/sys/lib:/lib:/usr/lib "
                         "$R/nbt_reset `cat $R/gateway 2>/dev/null`" % RT_DIR)
    deadline = time.monotonic() + 30
    while time.monotonic() < deadline:
        if channel.exit_status_ready():
            code = channel.recv_exit_status()
            if code != 0:
                err = channel.recv_stderr(65536) if channel.recv_stderr_ready() else b''
                out = channel.recv(65536) if channel.recv_ready() else b''
                raise InstallError('nbt_reset failed (%d): %s' % (code, (out + err).decode('utf-8', 'replace')))
            break
        if channel.closed or not transport.is_active():
            break
        time.sleep(0.1)
    log(tr('rebooted'))


def checked_gateway(text):
    """The gateway field as an IPv4 address, '' if empty; InstallError if it is something else (it goes into a file
    the head unit's page passes to a program)."""
    text = text.strip()
    if not text:
        return ''
    try:
        return str(ipaddress.IPv4Address(text))
    except ValueError:
        raise InstallError(tr('gateway_bad') % text)


# --------------------------------------------------------------------------------------------------------------------
def cli_consent(args):
    """Install and uninstall change the head unit: the warnings and the disclaimer first, confirmed with "yes" (or
    --accept-warnings, e.g. for scripts)."""
    if args.cli not in ('install', 'uninstall') or args.accept_warnings:
        return
    print('%s\n\n%s\n%s\n\n- %s\n- %s\n' % (tr('consent_title'), tr('consent_intro'), DISCLAIMER, tr('consent_read'),
                                            tr('consent_risk')))
    try:
        answer = input(tr('consent_cli'))
    except EOFError:
        answer = ''
    if answer.strip().lower() != 'yes':
        sys.exit(tr('consent_refused'))


def run_cli(args):
    if paramiko is None:
        sys.exit(tr('no_paramiko'))
    cli_consent(args)
    password = None if args.key else getpass.getpass('%s %s@%s: ' % (tr('password'), args.user, args.host))
    nbt = Nbt(args.host, args.port, args.user, password=password, key_file=args.key)
    try:
        if args.cli == 'logs':
            save_logs(nbt, print, args.output or 'nbt-aa-logs-%s.zip' % time.strftime('%Y%m%d-%H%M%S'),
                      args.root)
        elif args.cli == 'install':
            install(nbt, print, args.root, force=args.force, gateway=checked_gateway(args.gateway))
        elif args.cli == 'reboot':
            reboot(nbt, print)
        else:
            uninstall(nbt, print, args.root)
    finally:
        nbt.close()


def gui_consent(root):
    """The first page of the window: the warnings, the disclaimer and two boxes to tick. True = both ticked and
    Continue; False = Quit or the window closed."""
    import tkinter as tk
    from tkinter import scrolledtext, ttk

    page = ttk.Frame(root, padding=12)
    page.pack(fill='both', expand=True)
    ttk.Label(page, text=tr('consent_title'), font=('TkDefaultFont', 11, 'bold')).pack(anchor='w')
    ttk.Label(page, text=tr('consent_intro'), wraplength=600, justify='left').pack(anchor='w', pady=(6, 6))
    text = scrolledtext.ScrolledText(page, height=14, wrap='word')
    text.insert('1.0', DISCLAIMER)
    text.configure(state='disabled')
    text.pack(fill='both', expand=True)
    answer = tk.IntVar(value=0)   # 1 continue, 2 quit
    ticks = []
    bar = ttk.Frame(page)
    go = ttk.Button(bar, text=tr('consent_continue'), state='disabled', command=lambda: answer.set(1))

    def ticked(*_):
        go.configure(state='normal' if all(v.get() for v in ticks) else 'disabled')

    for key in ('consent_read', 'consent_risk'):
        var = tk.BooleanVar(value=False)
        ticks.append(var)
        row = ttk.Frame(page)
        row.pack(anchor='w', fill='x', pady=(8, 0))
        ttk.Checkbutton(row, variable=var, command=ticked).pack(side='left', anchor='n')
        label = ttk.Label(row, text=tr(key), wraplength=580, justify='left')
        label.pack(side='left', anchor='w')
        # the text ticks the box too (a ttk.Checkbutton cannot wrap its own text)
        label.bind('<Button-1>', lambda _e, v=var: (v.set(not v.get()), ticked()))
    bar.pack(anchor='e', pady=(12, 0))
    ttk.Button(bar, text=tr('consent_quit'), command=lambda: answer.set(2)).pack(side='right')
    go.pack(side='right', padx=(0, 8))
    root.protocol('WM_DELETE_WINDOW', lambda: answer.set(2))
    root.wait_variable(answer)
    page.destroy()
    root.protocol('WM_DELETE_WINDOW', root.destroy)
    return answer.get() == 1


def run_gui(args):
    import tkinter as tk
    from tkinter import filedialog, messagebox, scrolledtext, ttk

    root = tk.Tk()
    root.title(APP_NAME)
    root.minsize(640, 460)
    if not gui_consent(root):
        root.destroy()
        return
    frame = ttk.Frame(root, padding=12)
    frame.pack(fill='both', expand=True)
    ttk.Label(frame, text=tr('intro'), wraplength=600).grid(row=0, column=0, columnspan=4, sticky='w', pady=(0, 10))
    fields = {}
    for row, (key, default, show) in enumerate([('host', args.host, ''), ('port', str(args.port), ''),
                                                 ('user', args.user, ''), ('password', '', '*')], start=1):
        ttk.Label(frame, text=tr(key)).grid(row=row, column=0, sticky='w', pady=2)
        var = tk.StringVar(value=default)
        ttk.Entry(frame, textvariable=var, show=show, width=32).grid(row=row, column=1, sticky='w', pady=2)
        fields[key] = var
    # the car's gateway for the page's "Restart system": empty = the installer searches while installing
    ttk.Label(frame, text=tr('gateway')).grid(row=5, column=0, sticky='w', pady=2)
    fields['gateway'] = tk.StringVar(value=args.gateway)
    ttk.Entry(frame, textvariable=fields['gateway'], width=32).grid(row=5, column=1, sticky='w', pady=2)
    buttons = ttk.Frame(frame)
    buttons.grid(row=6, column=0, columnspan=4, sticky='w', pady=10)
    output = scrolledtext.ScrolledText(frame, height=16, state='disabled', font=('Courier', 9))
    output.grid(row=7, column=0, columnspan=4, sticky='nsew')
    frame.rowconfigure(7, weight=1)
    frame.columnconfigure(3, weight=1)
    messages = queue.Queue()
    widgets = []

    def log(text):
        messages.put(str(text))

    def pump():
        while not messages.empty():
            item = messages.get()
            if item == '\0done':
                for widget in widgets:
                    widget.configure(state='normal')
                continue
            if item.startswith('\0gateway '):
                fields['gateway'].set(item.split(' ', 1)[1])
                continue
            output.configure(state='normal')
            output.insert('end', item + '\n')
            output.see('end')
            output.configure(state='disabled')
        root.after(100, pump)

    def start(action, extra=None):
        if paramiko is None:
            messagebox.showerror(tr('error'), tr('no_paramiko'))
            return
        try:
            port = int(fields['port'].get())
        except ValueError:
            messagebox.showerror(tr('error'), 'Port?')
            return
        host, user, password = fields['host'].get().strip(), fields['user'].get().strip(), fields['password'].get()
        try:
            gateway = checked_gateway(fields['gateway'].get())
        except InstallError as exc:
            messagebox.showerror(tr('error'), str(exc))
            return
        for widget in widgets:
            widget.configure(state='disabled')
        log('--- ' + time.strftime('%H:%M:%S') + ' ' + tr('busy'))

        def work():
            nbt = None
            try:
                nbt = Nbt(host, port, user, password=password or None, key_file=args.key, log=log)
                if action == 'logs':
                    save_logs(nbt, log, extra, args.root)
                elif action == 'install':
                    install(nbt, log, args.root, gateway=gateway)
                else:
                    uninstall(nbt, log, args.root)
            except InstallError as exc:
                log('%s: %s' % (tr('error'), exc))
            except Exception as exc:  # unexpected: show it instead of dying silently
                log('%s: %s: %s' % (tr('error'), type(exc).__name__, exc))
            finally:
                if nbt:
                    nbt.close()
                messages.put('\0done')

        threading.Thread(target=work, daemon=True).start()

    def do_search():
        host = fields['host'].get().strip()
        for widget in widgets:
            widget.configure(state='disabled')
        log(tr('gateway_searching'))

        def work():
            found = find_gateway(host)
            if found:
                messages.put('\0gateway ' + found)
                log(tr('gateway_search_found') % found)
            else:
                log(tr('gateway_search_none'))
            messages.put('\0done')

        threading.Thread(target=work, daemon=True).start()

    search = ttk.Button(frame, text=tr('gateway_search'), command=do_search)
    search.grid(row=5, column=2, sticky='w', padx=(8, 0), pady=2)
    widgets.append(search)

    def do_uninstall():
        if messagebox.askyesno(APP_NAME, tr('confirm_uninstall')):
            start('uninstall')

    def do_logs():
        target = filedialog.asksaveasfilename(defaultextension='.zip',
                                              initialfile='nbt-aa-logs-%s.zip' % time.strftime('%Y%m%d-%H%M%S'))
        if target:
            start('logs', target)

    for column, (key, command) in enumerate([('install', lambda: start('install')), ('uninstall', do_uninstall),
                                             ('logs', do_logs)]):
        button = ttk.Button(buttons, text=tr(key), command=command)
        button.grid(row=0, column=column, padx=(0, 8))
        widgets.append(button)
    log(tr('consent_given'))
    try:
        manifest = json.loads((payload_dir() / 'manifest.json').read_text(encoding='utf-8'))
        log('Package: %s (%d files)' % (manifest.get('version', '?'), len(manifest['files'])))
    except Exception as exc:
        log('%s: payload: %s' % (tr('error'), exc))
    if paramiko is None:
        log(tr('no_paramiko'))
    pump()
    root.mainloop()


def main():
    parser = argparse.ArgumentParser(description=APP_NAME)
    parser.add_argument('--cli', choices=['install', 'uninstall', 'logs', 'reboot'], help='run without a window')
    parser.add_argument('--host', default=DEFAULT_HOST)
    parser.add_argument('--port', type=int, default=22)
    parser.add_argument('--user', default='root')
    parser.add_argument('--output', help='logs: target zip file')
    parser.add_argument('--force', action='store_true', help='install: write every file, also the unchanged ones')
    parser.add_argument('--gateway', default='', help='install: IP address of the car\'s gateway for "Restart system" '
                                                      '(default: searched)')
    parser.add_argument('--accept-warnings', action='store_true',
                        help='install / uninstall: confirm the safety warnings and the disclaimer (README.md) without '
                             'being asked')
    # development only: key login and installing below a test directory (e.g. in a QNX build VM)
    parser.add_argument('--key', help=argparse.SUPPRESS)
    parser.add_argument('--root', default='', help=argparse.SUPPRESS)
    args = parser.parse_args()
    if args.cli:
        try:
            run_cli(args)
        except InstallError as exc:
            sys.exit('%s: %s' % (tr('error'), exc))
    else:
        run_gui(args)


if __name__ == '__main__':
    main()
