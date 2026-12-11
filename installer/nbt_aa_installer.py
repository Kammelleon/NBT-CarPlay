#!/usr/bin/env python3
"""NBT Android Auto installer.

Writes the Android Auto package (service + iDrive's "CarPlay / Android Auto" page, opened by holding BACK) to a BMW NBT head unit over
SSH. The user only enters the head unit's IP address and the root password; nothing is stored on the computer.

What it changes on the head unit (and nothing else):
  /var/opt/hmi/data/rw/NbtAndroidAutoRT/        settings, vid.dpi, logs/, snapshots/, the slot file, and the
                                                two slots slot-a/ and slot-b/: each a complete version (the real
                                                plugin, its XML and texts, boot.sh, the programs, the certificates)
  /var/opt/hmi/data/rw/Plugins/NbtAndroidAuto/  the loader libNbtAndroidAuto.so and the manifest: iDrive loads the
                                                loader, which loads the plugin of a slot (apps/hmi-loader/aa_loader.c)
An install goes into one slot, by default the one not running, so the running version stays as the fallback.
The --slot a|b option or the window's Slot field can choose another slot. The installer sets "installing" and
the legacy "unproven" veto before writing. It removes "state", "keyoff", "retry", "unproven" and "proven"
before releasing "installing" and selecting the completed slot. The new version must run for two minutes to
prove itself. The reboot through nbt_reset can refund a strike on the running slot's unproven attempt.
Every file is written as
<name>.tmp, read back and compared byte by byte, and only then renamed into place. The loader and the manifest change
together: written into NbtAndroidAutoRT/plugin.new and swapped in with two renames. Uninstall removes exactly these
two directories and the loader's link, info and attempt record in RAM. In memory only (gone at the next reboot):
the loader's link /fs/ram3/nbt-aa-slot, boot.sh's link of
the CarPlay call library for natp (/opt/speech/lib/liba2i_client.so), /fs/ram3, /dev/shmem.

Before anything changes on the head unit the user confirms the safety warnings and the disclaimer: in the window on its
first page, without it by typing "yes" (or --accept-warnings).

GUI:  python3 nbt_aa_installer.py
CLI:  python3 nbt_aa_installer.py --cli install|uninstall|logs|reboot [--host 169.254.199.99] [--slot a|b] [--dry-run]
Needs: Python 3.8+ with tkinter (GUI) and paramiko (pip install paramiko). The release builds bundle both.
"""
import argparse
import getpass
import hashlib
import io
import json
import locale
import os
import posixpath
import queue
import re
import shlex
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
SLOT_FILE = RT_DIR + '/slot'                    # "a" / "b": the slot the loader starts
SLOT_INFO = '/fs/ram3/nbt-aa-slot-info'         # the loader, this boot: running=a|b|none|disabled
SLOT_LINK = '/fs/ram3/nbt-aa-slot'              # the loader's link to the running slot
SLOT_LOADED = '/fs/ram3/nbt-aa-loaded'
SLOT_MARK = 'unproven'
SLOT_LOCK = 'installing'
SLOT_RECORDS = ('state', 'keyoff', 'retry', SLOT_MARK, 'proven')

# --------------------------------------------------------------------------------------------------------------------
# The safety net (user 2026-12-07, after the slot cleanup ran rm -rf on <slot>/. and <slot>/..): every command is
# checked before it is sent. A command that changes files may name only paths inside our two folders (and the
# loader's two RAM files); no '.' or '..' in a path, no wildcards, no variables, a relative path only after a cd into
# our folders; slay only for our own programs. Anything else is refused and nothing of that command reaches the head
# unit. The dry run (--dry-run) sends only the commands that read (READS) and prints the others.
CHANGES = {'rm', 'rmdir', 'mv', 'cp', 'touch', 'mkdir', 'chmod', 'ln'}
READS = {'uname', 'test', 'ls', 'cksum', 'cat', 'pidin', 'grep', 'sed', 'true'}
OUR_PROGRAMS = {'native_service', 'nbt_cluster'}
SEPARATORS = {'&&', '||', ';', '(', ')', '|', '&'}


def simple_commands(command):
    """[(words, redirect targets)] of a shell command line, split at && || ; ( ) | &."""
    lex = shlex.shlex(command, posix=True, punctuation_chars=True)
    lex.whitespace_split = True
    result, words, targets, redirect = [], [], [], False
    for token in list(lex) + [';']:
        if token in SEPARATORS:
            if words or targets:
                result.append((words, targets))
            words, targets = [], []
        elif token in ('>', '>>'):
            redirect = True
        elif redirect:
            targets.append(token)
            redirect = False
        else:
            words.append(token)
    return result


def refused(command, root=''):
    """Why command must not be sent, or None."""
    allowed = [RT_DIR, PLUGIN_DIR, SLOT_LINK, SLOT_INFO, SLOT_LOADED]
    if root:
        allowed.extend((root + RT_DIR, root + PLUGIN_DIR))
    try:
        commands = simple_commands(command)
    except ValueError as exc:
        return 'cannot read the command (%s)' % exc
    cwd = None

    def outside(path):
        if any(c in path for c in '*?[$`~'):
            return 'a wildcard or variable in %s' % path
        if not path.startswith('/'):
            if cwd is None:
                return 'a relative path without a cd into our folders: %s' % path
            path = cwd + '/' + path
        if any(part in ('.', '..') for part in path.split('/')):
            return "'.' or '..' in %s" % path
        path = posixpath.normpath(path)
        if not any(path == a or path.startswith(a + '/') for a in allowed):
            return 'outside our folders: %s' % path
        return None

    for words, targets in commands:
        while words and '=' in words[0] and not words[0].startswith('/'):
            words = words[1:]                      # VAR=value before the program
        for target in targets:
            if target == '/dev/null':
                continue
            problem = outside(target)
            if problem:
                return 'writes ' + problem
        if not words:
            continue
        verb, args = posixpath.basename(words[0]), [w for w in words[1:] if not w.startswith('-')]
        if verb == 'cd':
            problem = outside(args[0]) if args else 'cd without a folder'
            if problem:
                return problem
            cwd = posixpath.normpath(args[0] if args[0].startswith('/') else (cwd or '') + '/' + args[0])
        elif verb in CHANGES:
            if verb == 'chmod':
                args = args[1:]                    # the mode
            if not args:
                return '%s without a path' % verb
            for arg in args:
                if arg == '2':                     # the 2 of 2>/dev/null
                    continue
                problem = outside(arg)
                if problem:
                    return '%s: %s' % (verb, problem)
        elif verb == 'slay':
            if not args or args[-1] not in OUR_PROGRAMS:
                return 'slay of a program that is not ours: %s' % ' '.join(words)
    return None


def reads_only(command):
    """True when every part of command only reads (the dry run sends these)."""
    try:
        commands = simple_commands(command)
    except ValueError:
        return False
    for words, targets in commands:
        if any(t not in ('/dev/null',) for t in targets):
            return False
        if words and posixpath.basename(words[0]) not in READS:
            return False
    return True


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
    'reboot': ('Head Unit neu starten', 'Reboot head unit'),
    'intro': ('Laptop per Ethernet (ENET) mit dem Auto verbinden, Zuendung an, IP und root-Passwort eingeben.',
              'Connect the laptop to the car via Ethernet (ENET), ignition on, enter IP and root password.'),
    'confirm_uninstall': ('Android Auto wirklich vom NBT entfernen?', 'Really remove Android Auto from the NBT?'),
    'confirm_reboot': ('Head Unit wirklich neu starten?', 'Really reboot the head unit?'),
    'done_install': ('Fertig. Jetzt das iDrive neu starten (Knopf "Head Unit neu starten" oder Ein/Aus-Knopf ca. 30 s '
                     'halten). Danach: BACK gedrueckt halten oeffnet CarPlay / Android Auto.',
                     'Done. Now restart iDrive (the "Reboot head unit" button, or hold the power button for about '
                     '30 s). Then: hold BACK to open CarPlay / Android Auto.'),
    'done_uninstall': ('Entfernt. Nach dem naechsten iDrive-Neustart ist alles weg.',
                       'Removed. Everything is gone after the next iDrive restart.'),
    'busy': ('Bitte warten ...', 'Please wait ...'),
    'rebooting': ('Starte die Head Unit neu (nbt_reset) ...', 'Rebooting the head unit (nbt_reset) ...'),
    'reboot_no_bin': ('nbt_reset ist auf der Head Unit noch nicht installiert, versuche direkten Reset ueber ENET ...',
                      'nbt_reset is not installed on the head unit yet, trying direct reset over ENET ...'),
    'gateway_searching': ('Suche das Gateway des Autos (HSFZ) ...', 'Searching for the car\'s gateway (HSFZ) ...'),
    'gateway_found': ('Gateway gefunden: %s', 'Gateway found: %s'),
    'gateway_none': ('Kein Gateway gefunden: ENET-Kabel und Zuendung pruefen, oder Passwort fuer SSH eingeben.',
                     'No gateway found: check the ENET cable and ignition, or enter the SSH password.'),
    'reboot_via_gateway': ('Sende den Reset ueber das Gateway %s (direkt vom Laptop) ...',
                           'Sending the reset through the gateway %s (directly from the laptop) ...'),
    'rebooted': ('Die Head Unit startet neu.', 'The head unit is rebooting.'),
    'no_paramiko': ('Das Python-Paket "paramiko" fehlt: pip install paramiko',
                    'The Python package "paramiko" is missing: pip install paramiko'),
    'error': ('Fehler', 'Error'),
    'slot': ('Slot', 'Slot'),
    'slot_auto': ('der nicht laufende (Standard)', 'the one not running (default)'),
    'slot_target': ('Installiere in Slot %s (laeuft gerade: %s)', 'Installing into slot %s (running now: %s)'),
    'slot_none': ('keiner', 'none'),
    'slot_done': ('Slot %s ist komplett und wird ab dem naechsten Start verwendet.',
                  'Slot %s is complete and is used from the next start on.'),
    'old_payload': ('Das Paket ist von vor den Slots (2026-12-06): mit make_payload.py neu bauen.',
                    'The package is from before the slots (2026-12-06): rebuild it with make_payload.py.'),
    'credits': ('Credits / Lizenzen', 'Credits / licenses'),
    'old_package': ('Auf dem NBT liegt ein Paket von 2026.11.28 oder aelter (%s). Dieses Paket hat andere Dateien und '
                    'einen anderen Menueplatz: bitte zuerst "Deinstallieren", das NBT neu starten und dann noch einmal '
                    '"Installieren / Aktualisieren". Es wurde nichts geschrieben.',
                    'The head unit has a package of 2026.11.28 or older (%s). This package has other files and another '
                    'menu place: please click "Uninstall" first, restart the NBT and then click "Install / Update" '
                    'again. Nothing was written.'),
    'guard_was': ('HINWEIS: Der Neustart-Schutz hatte den automatischen Start abgeschaltet (%s). Das NBT war mehrmals '
                  'kurz nach dem Start des Dienstes neu gestartet. Der Schutz ist jetzt zurueckgesetzt. Tritt es wieder '
                  'auf: Telefon abstecken und die Diagnose-Logs melden.',
                  'NOTE: the restart guard had switched the automatic start off (%s). The head unit had restarted '
                  'several times shortly after the service started. The guard is reset now. If it happens again: '
                  'unplug the phone and report the diagnostic logs.'),
    'privacy_done': ('Vor dem Speichern gefiltert (Adressen, Telefonname, Seriennummern): %d Stellen, siehe '
                     'privacy.txt im Zip. Bitte das Zip vor dem Veroeffentlichen trotzdem durchsehen.',
                     'Filtered before saving (addresses, phone name, serial numbers): %d places, see '
                     'privacy.txt in the zip. Please still look through the zip before posting it.'),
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


# Who wrote what, shown at the start and under "Credits / licenses".
SOURCE_URL = 'https://github.com/Kammelleon/NBT-CarPlay'
CREDITS = ('Built on Valentin Radu\'s fork, https://github.com/valinet/nbt-android-auto: the picture (nbt_decoder), '
           'CarPlay (nbt_carplay), the sound through the car, calls, the instrument cluster\'s lists, the iDrive pages '
           'and the head unit reset (nbt_reset) are his work. '
           'Copyright (c) 2026 Valentin Radu <valentin.radu@valinet.ro>\n'
           'Installer, instrument cluster navigation and radio panel keys: JayJay3071, '
           'https://github.com/JayJay3071/nbt-android-auto\n'
           'Android Auto core and controller code: NBT-AAD, Copyright (c) 2026 nanaisu, '
           'https://github.com/Sq00ky/Supra-iDrive6-Android-Auto\n'
           'Source of everything, licenses: ' + SOURCE_URL)


def credits_text():
    """CREDITS plus the licenses of the programs (NOTICE.md in the source)."""
    return ('%s\n\n'
            'Required Notice: Copyright (c) 2026 Valentin Radu <valentin.radu@valinet.ro>\n'
            'Required Notice: Copyright (c) 2026 nanaisu - NBT-AAD '
            '(https://github.com/Sq00ky/Supra-iDrive6-Android-Auto)\n'
            'Required Notice: Copyright (c) 2026 JayJay3071 and the NBT Android Auto contributors\n\n'
            'nbt_decoder, nbt_carplay, nbt_reset and this installer are licensed under the GNU General Public '
            'License version 3, the other programs under the PolyForm Noncommercial License 1.0.0 (noncommercial use '
            'only). Details and source: %s (NOTICE.md)' % (CREDITS, SOURCE_URL))


class InstallError(Exception):
    pass


# --------------------------------------------------------------------------------------------------------------------
# SSH access (exec channels only: the NBT's sshd has no reliable SFTP)
class Nbt:
    def __init__(self, host, port, user, password=None, key_file=None, log=print, dry_run=False):
        self.log = log
        self.root = ''          # install / uninstall / save_logs set it (a test directory below which they work)
        self.dry_run = dry_run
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
        problem = refused(command, self.root)
        if problem:
            raise InstallError('Refused, nothing of it sent to the head unit (%s): %s' % (problem, command))
        if self.dry_run and not reads_only(command):
            self.log('  dry run, not sent: %s' % command)
            return 0, b'', b''
        return self.execute(command, stdin, timeout, check)

    def execute(self, command, stdin, timeout, check):
        """The command over an exec channel (only through run, which checks it first)."""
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
        if self.dry_run:
            problem = refused("cat > '%s'" % tmp, self.root)
            if problem:
                raise InstallError('Refused (%s): %s' % (problem, target))
            self.log('  dry run, not written: %s (%d bytes)' % (target, len(data)))
            return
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


def slot_state(nbt, root=''):
    """(running, selected): the slot the loader started at this boot ('a', 'b' or None, from its info file in RAM) and
    the one the slot file names ('a' when it is missing, as the loader reads it)."""
    running = None
    if not root:
        _, out, _ = nbt.run("cat '%s'" % SLOT_INFO, check=False)
        for line in out.decode('ascii', 'replace').splitlines():
            if line in ('running=a', 'running=b'):
                running = line[8]
    _, out, _ = nbt.run("cat '%s'" % (root + SLOT_FILE), check=False)
    selected = 'b' if out.decode('ascii', 'replace').strip().lower().startswith('b') else 'a'
    return running, selected


def listing(nbt, folder):
    """The names in a folder on the head unit, without '.' and '..': its ls lists them for root (car 2026-12-07: the
    slot cleanup took them for old files, and 'rm -rf <slot>/.' removed the slot just written)."""
    _, out, _ = nbt.run("ls '%s'" % folder, check=False)
    return [n for n in out.decode('utf-8', 'replace').split() if n not in ('.', '..') and '/' not in n]


def write_files(nbt, log, entries, force):
    """entries with 'path' (where it goes): written unless the head unit has the same content (CRC and size as
    `cksum` reports; force writes everything)."""
    sums = {} if force else installed_sums(nbt, [e['path'] for e in entries])
    skipped = 0
    for entry in entries:
        name = entry['path'].split('/')[-1]
        if sums.get(entry['path']) == (posix_cksum(entry['data']), len(entry['data'])):
            nbt.run("chmod %s '%s'" % (entry['mode'], entry['path']))
            log('  same  %-46s %8d bytes' % (name, len(entry['data'])))
            skipped += 1
            continue
        log('  write %-46s %8d bytes' % (name, len(entry['data'])))
        nbt.put(entry['data'], entry['path'], entry['mode'])
    return skipped


def install_plugin_folder(nbt, log, root, entries, force):
    """Plugins/NbtAndroidAuto: the loader and the manifest, nothing else. Left alone when it holds exactly these with
    the same content; else both are written into NbtAndroidAutoRT/plugin.new and swapped in with one command (two
    renames), so iDrive finds the old pair, no folder (it loads nothing) or the new pair, never one of each."""
    folder = root + PLUGIN_DIR
    names = sorted(e['path'].split('/')[-1] for e in entries)
    present = listing(nbt, folder)
    sums = {} if force else installed_sums(nbt, [e['path'] for e in entries])
    if sorted(present) == names and all(
            sums.get(e['path']) == (posix_cksum(e['data']), len(e['data'])) for e in entries):
        for name in names:
            log('  same  %-46s' % name)
        return
    staging, old = root + RT_DIR + '/plugin.new', root + RT_DIR + '/plugin.old'
    nbt.run("rm -rf '%s' '%s' && mkdir -p '%s'" % (staging, old, staging))
    for entry in entries:
        name = entry['path'].split('/')[-1]
        log('  write %-46s %8d bytes' % (name, len(entry['data'])))
        nbt.put(entry['data'], staging + '/' + name, entry['mode'])
    # one command: the head unit finishes it even if the connection drops right after
    nbt.run("(test ! -d '%s' || mv '%s' '%s') && mv '%s' '%s' && rm -rf '%s'" % (folder, folder, old, staging, folder, old))
    log('  %s: the loader and the manifest swapped in' % PLUGIN_DIR)


def install(nbt, log, root='', force=False, slot=None):
    nbt.root = root
    manifest = load_manifest()
    if manifest.get('layout') != 'slots':
        raise InstallError(tr('old_payload'))
    log('Package %s, %d files' % (manifest.get('version', '?'), len(manifest['files'])))
    # Before anything is written (preflight() below already makes the folders and a test file), because the answer
    # promises that nothing was written: the package up to 2026.11.28 (sound as a Bluetooth music device: iap.sh) has
    # other programs, settings files and another menu place. This one has only been installed on a head unit without
    # it, so it does not go on top of it.
    if nbt.run("test -f '%s/iap.sh'" % (root + RT_DIR), check=False)[0] == 0:
        _, before, _ = nbt.run("cat '%s/VERSION'" % (root + RT_DIR), check=False)
        raise InstallError(tr('old_package') % (before.decode('ascii', 'replace').strip() or '?'))
    preflight(nbt, log, root)
    nbt.run("chmod 700 '%s'" % (root + RT_DIR))
    running, selected = slot_state(nbt, root)
    # by default the slot not running: the running version stays as the fallback (nothing running from a slot, as
    # before the first install with slots: the slot file's, a)
    target = slot or ('b' if running == 'a' else 'a' if running == 'b' else selected)
    log(tr('slot_target') % (target.upper(), running.upper() if running else tr('slot_none')))
    slot_dir = '%s%s/slot-%s' % (root, RT_DIR, target)
    plugin, rest = [], []
    for entry in manifest['files']:
        entry = dict(entry, path=root + entry['target'].replace('{slot}', '%s/slot-%s' % (RT_DIR, target)))
        (plugin if entry['path'].startswith(root + PLUGIN_DIR + '/') else rest).append(entry)
    # the loader skips the slot while the installing lock is present; an older loader honours only the mark
    nbt.run("mkdir -p '%s' && touch '%s/%s' '%s/%s'" % (slot_dir, slot_dir, SLOT_LOCK, slot_dir, SLOT_MARK))
    for directory in sorted({e['path'].rsplit('/', 1)[0] for e in rest}):
        nbt.run("mkdir -p '%s'" % directory)     # every target directory exists before the first write
    skipped = write_files(nbt, log, rest, force)
    log('  %d of %d files unchanged, not written again' % (skipped, len(rest)))
    # files of an older version that this package does not have (boot.sh would still start a program it finds)
    keep = {e['path'].split('/')[-1] for e in rest if e['path'].startswith(slot_dir + '/')}
    keep.update((SLOT_LOCK, 'version', *SLOT_RECORDS))
    for name in listing(nbt, slot_dir):
        if name not in keep:
            log('  remove %s (not in this package)' % name)
            nbt.run("rm -rf '%s/%s'" % (slot_dir, name), check=False)
    # the package version alone (user 2026-12-07: the commit says more than the install date); About shows it
    nbt.put(('%s\n' % manifest.get('version', '?')).encode('ascii'), slot_dir + '/version', '644')
    # the runtime marks must be cleared before the loader can start the completed slot
    nbt.run('rm -f ' + ' '.join("'%s/%s'" % (slot_dir, name) for name in SLOT_RECORDS))
    nbt.run("rm -f '%s/%s'" % (slot_dir, SLOT_LOCK))
    nbt.put((target + '\n').encode('ascii'), root + SLOT_FILE, '644')
    log(tr('slot_done') % target.upper())
    # 3. the loader and the manifest (unchanged after the first install with slots)
    install_plugin_folder(nbt, log, root, plugin, force)
    # 4. before the slots (until 2026-12-06) the programs, boot.sh and the plugin's files were in the package folder
    #    itself: gone now that the loader is in place (settings and logs stay)
    moved = sorted({e['path'].split('/')[-1] for e in rest if e['path'].startswith(slot_dir + '/')} | {'VERSION'})
    nbt.run("cd '%s' && rm -f %s" % (root + RT_DIR, ' '.join("'%s'" % n for n in moved)), check=False)
    # an older loader's empty mark on the running slot: this install and the reboot after it are no crash
    if not root and slot_state(nbt, root)[0]:
        nbt.run("test -s '%s/%s' || rm -f '%s/%s'" % (SLOT_LINK, SLOT_MARK, SLOT_LINK, SLOT_MARK), check=False)
    dpi = root + RT_DIR + '/vid.dpi'
    nbt.run("test -f '%s' || echo 100 > '%s'" % (dpi, dpi))
    nbt.run("rm -f '%s/disabled'" % (root + RT_DIR))
    # the restart guard of boot.sh ("<fast starts> <starts skipped>"): an install / update gives it a fresh start
    _, guard, _ = nbt.run("cat '%s/boot.guard'" % (root + RT_DIR), check=False)
    guard = guard.decode('ascii', 'replace').split()
    if len(guard) == 2 and guard[1].isdigit() and int(guard[1]) > 0:
        log(tr('guard_was') % ' '.join(guard))
    nbt.run("rm -f '%s/boot.guard'" % (root + RT_DIR))
    # the car's gateway address, stored until 2026-12-07 for nbt_reset: it now talks to the head unit's own diagnostic
    # server (apps/reset/hsfz.h)
    nbt.run("rm -f '%s/gateway'" % (root + RT_DIR), check=False)
    _, out, _ = nbt.run("ls -l '%s' '%s' '%s'" % (root + RT_DIR, slot_dir, root + PLUGIN_DIR), check=False)
    log(out.decode('utf-8', 'replace').rstrip())
    log(tr('done_install'))


def uninstall(nbt, log, root=''):
    nbt.root = root
    preflight_root = root + '/var/opt/hmi/data/rw'
    if nbt.run("test -d '%s'" % preflight_root, check=False)[0] != 0:
        raise InstallError('HMI data directory not found.')
    nbt.run("test -d '%s' && touch '%s/disabled'" % (root + RT_DIR, root + RT_DIR), check=False)
    if not root:
        log('  stopping the Android Auto service')
        nbt.run('slay -f -Q -s TERM native_service', check=False)
        nbt.run('slay -f -Q -s TERM nbt_cluster', check=False)     # hides its cluster graphics on exit
        time.sleep(3)
    if not root:
        nbt.run("rm -f '%s' '%s' '%s'" % (SLOT_LINK, SLOT_INFO, SLOT_LOADED), check=False)
    for directory in (PLUGIN_DIR, RT_DIR):
        nbt.run("rm -r '%s'" % (root + directory), check=False)
        still = nbt.run("test -e '%s'" % (root + directory), check=False)[0] == 0
        log('  %s %s' % ('NOT removed' if still else 'removed', directory))
        if still:
            raise InstallError('Could not remove ' + directory)
    log(tr('done_uninstall'))


# What the saved zip should not carry: it is made to be attached to a public report. Applied on the PC to every text
# file that goes into the zip; the files on the head unit are not touched. The shapes are the ones the logs really
# have (the CarPlay session log prints the phone's SETUP request with  name: "..."  and  deviceID: "aa:bb:..."; the
# system log's Bluetooth lines carry addresses). Of an address the first three bytes stay: they name the maker and
# tell two devices apart in most cases. This is a filter of shapes, not a promise: privacy.txt in the zip says what
# was changed, and the zip is still to be looked through before it is posted.
PRIVACY_RULES = [
    ('device address (last three bytes)',
     re.compile(rb'(?<![0-9A-Fa-f:-])((?:[0-9A-Fa-f]{2}[:-]){2}[0-9A-Fa-f]{2})(?:[:-][0-9A-Fa-f]{2}){3}(?![0-9A-Fa-f:-])'),
     rb'\1:xx:xx:xx'),
    # a name may have a quotation mark in it: up to the mark that is followed by what follows a name in that line
    ('phone name', re.compile(rb'(?<![A-Za-z])name: "[^\r\n]*?"(?=, [A-Za-z]+: |[ \t]*[}\r\n]|$)'), rb'name: "<removed>"'),
    # nbt_carplay's own lines (plugins/carplay): airplay: iPhone "<name>" (...);  Wi-Fi "<network name>", channel ...;
    # InitiateCall <number as dialled, with or without +> (nbt_knob, ...);  pair: ... (HostID <id>);
    # airplay: identity <id>, key ...;  airplay: pair-setup M5 / pair-verify ...: iPhone <id> ...
    ('phone name', re.compile(rb'(?<![A-Za-z])iPhone "[^\r\n]*"(?= \()'), rb'iPhone "<removed>"'),
    ('Wi-Fi network name', re.compile(rb'(?<![A-Za-z])Wi-Fi "[^\r\n]*"(?=, channel| \()'), rb'Wi-Fi "<removed>"'),
    ('dialled number', re.compile(rb'InitiateCall (?!redial \()[^\r\n]*? \(nbt_knob'), rb'InitiateCall <removed> (nbt_knob'),
    ('pairing identifier', re.compile(rb'\bHostID [^\s)]+'), rb'HostID <removed>'),
    ('pairing identifier', re.compile(rb'(airplay: (?:new )?identity) [^\s,]+(?:, key [0-9A-Fa-f]+\.*)?'), rb'\1 <removed>'),
    # nbt_knob's lines about the instrument cluster's telephone lists (knob.log): the rows are names and numbers
    ('dialled number', re.compile(rb'(\[Cluster\] to the iPhone: dial) [^\r\n]*'), rb'\1 <removed>'),
    ('dialled number', re.compile(rb'(\[Cluster\] push on "dial) [^\r\n]*(?=" \()'), rb'\1 <removed>'),
    ('rows of a telephone list',
     re.compile(rb'(\[Cluster\] (?:recent calls|favourites|incoming call|dialling|call|call ended) \([^)\r\n]*\), '
                rb'list [0-9A-Fa-f]{2}: )[^\r\n]*(?=; focus [0-9])'), rb'\1<removed>'),
    ('pairing identifier', re.compile(rb'(pair-setup M5|pair-verify(?: done)?): iPhone [^\s,]+'), rb'\1: iPhone <removed>'),
    # an IPv6 link-local address is made from the device address
    ('link-local network address', re.compile(rb'(?i)(?<![0-9a-f:])fe80:[0-9a-f:]*[0-9a-f](?:%[0-9A-Za-z]+)?'),
     rb'fe80::<removed>'),
    ('serial number', re.compile(rb'(?i)(?<![A-Za-z])(serial(?:[ _]?number)?|udid|imei)("?[ \t]*[:=][ \t]*"?)[^\s",}]+'),
     rb'\1\2<removed>'),
    ('17 characters shaped like a vehicle number',
     re.compile(rb'(?<![A-Za-z0-9])(?=[A-HJ-NPR-Z0-9]{0,16}[A-HJ-NPR-Z])(?=[A-HJ-NPR-Z0-9]{0,16}[0-9])'
                rb'[A-HJ-NPR-Z0-9]{17}(?![A-Za-z0-9])'), b'<17 characters removed>'),
    ('telephone number', re.compile(rb'(?<![0-9A-Za-z])\+[0-9]{9,15}(?![0-9])'), b'<number removed>'),
]


def scrub(data):
    """data (bytes of one file for the zip) with PRIVACY_RULES applied, and {rule name: places changed}. A file with
    more than four zero bytes that are also more than one byte in a hundred is taken as not being text and returned
    as it is, with None in place of the counts (a log stays a log with a stray zero byte in it: one such byte must
    not switch the filter off for the whole file, however short it is)."""
    zeros = data.count(b'\x00')
    if zeros > 4 and zeros * 100 > len(data):
        return data, None
    counts = {}
    for name, pattern, replacement in PRIVACY_RULES:
        data, n = pattern.subn(replacement, data)
        if n:
            counts[name] = counts.get(name, 0) + n
    return data, counts


def sessions_summary(journal):
    """What native_service's session journal (sessions.log.1 + sessions.log, as text) says, as the text of summary.txt
    in the saved zip: how many sessions, how each kind of end was counted, the last ones in full. The journal's lines
    are  <seconds since the head unit started> <text>  with  service start,  session N start kind=...  and
    session N end kind=... session_ms=... result=... phase=...  A session whose end line is missing when the service
    starts again was cut off with the service (a reset of the head unit, power off, or the service was stopped),
    unless the journal's own limit (30 lines in any 60 s, native_service) may have left the end line out: then it
    is LINES_LEFT_OUT, because nothing can be said."""
    starts, sessions, open_session = 0, [], None
    times = []     # when the lines of the present run of the service were written

    def limit_reached(since):
        """Could a line written at `since` or later have been left out? Only with 30 written lines inside 60 s that
        reach to within 60 s of it."""
        return any(times[i + 29] - times[i] < 60 and times[i] > since - 60 for i in range(len(times) - 29))

    for line in journal.splitlines():
        found = re.match(r'\s*(\d+\.\d+) (.*)$', line)
        if not found:
            continue
        at, text = found.group(1), found.group(2)
        if text.startswith('service start'):
            starts += 1
            if open_session:
                open_session['result'] = 'LINES_LEFT_OUT' if limit_reached(float(open_session['at'])) else 'CUT_OFF'
                open_session = None
            times = [float(at)]     # the limit counts this line too
            continue
        times.append(float(at))
        found = re.match(r'session (\d+) (start|end)\b(.*)$', text)
        if not found:
            continue
        fields = dict(re.findall(r'(\w+)=(\S+)', found.group(3)))
        if found.group(2) == 'start':
            open_session = {'n': found.group(1), 'at': at, 'kind': fields.get('kind', '?'), 'result': 'NO_END_LINE'}
            sessions.append(open_session)
        else:
            if not open_session or open_session['n'] != found.group(1):   # its start line is in an older, deleted part
                sessions.append({'n': found.group(1), 'at': '?', 'kind': fields.get('kind', '?')})
            sessions[-1].update(fields)
            sessions[-1].setdefault('result', '')
            if not sessions[-1]['result'] or sessions[-1]['result'] == 'NO_END_LINE':
                sessions[-1]['result'] = 'NO_SUMMARY'
            open_session = None
    lines = ['From the session journal (sessions.log; times are seconds since the head unit started).',
             'CUT_OFF: the service started again with this session still open (reset of the head unit, power off or',
             'a restart of the service). NO_END_LINE: the last session in the journal has no end line (it may be',
             'running, or it ended with the head unit). NO_SUMMARY: the program ended without its summary line.',
             'LINES_LEFT_OUT: no end line, and the journal was at its limit of 30 lines a minute, so the line may',
             'just not have been written.', '',
             'starts of the service: %d' % starts, 'sessions: %d' % len(sessions)]
    if not sessions:
        return '\n'.join(lines) + '\n'
    counts = {}
    for one in sessions:
        key = '%s %s' % (one['kind'], one['result']) + (' in ' + one['phase'] if one.get('phase') else '')
        counts[key] = counts.get(key, 0) + 1
    lines += ['', 'how they ended:'] + ['  %3d x %s' % (n, key) for key, n in sorted(counts.items(), key=lambda i: (-i[1], i[0]))]
    lines += ['', 'the last sessions (oldest first):']
    for one in sessions[-12:]:
        rest = ' '.join('%s=%s' % (key, one[key]) for key in sorted(one) if key not in ('n', 'at', 'kind', 'result'))
        lines.append('  at %s session %s %s: %s %s' % (one['at'], one['n'], one['kind'], one['result'], rest))
    return '\n'.join(lines).rstrip() + '\n'


def save_logs(nbt, log, target_zip, root=''):
    nbt.root = root
    rt = root + RT_DIR
    sources = []
    for directory in (rt + '/logs', rt + '/logs.prev', rt + '/snapshots'):
        if nbt.run("test -d '%s'" % directory, check=False)[0] == 0:
            sources += [directory + '/' + name for name in listing(nbt, directory)]
    sources += ['/fs/ram3/nbt-aa-plugin.log', '/fs/ram3/nbt-aa-boot.log', '/fs/ram3/nbt-aa-state', '/fs/ram3/nbt-cluster.log',
                '/fs/ram3/nbt-aa-native/native.log', '/fs/ram3/nbt-aa-native/native.log.1',
                '/fs/ram3/nbt-aa-native/native.log.head', '/fs/ram3/nbt-a2i-shim.log', '/fs/ram3/nbt-cp-bt-mode',
                '/fs/ram3/nbt-aa-native/decoder.notes', SLOT_INFO, root + SLOT_FILE, rt + '/slot-a/version',
                rt + '/slot-b/version', rt + '/vid.dpi', '/fs/ram3/nbt-reboot.log',
                rt + '/sessions.log', rt + '/sessions.log.1', rt + '/boot.guard', rt + '/boot.guard.log',
                rt + '/boot.history', rt + '/alive']
    count = 0
    places = 0
    journal = False   # the session journal is there, for summary.txt
    changed = []      # (name in the zip, {rule: places}) or (name, None) for a file left as it is
    with zipfile.ZipFile(target_zip, 'w', zipfile.ZIP_DEFLATED) as archive:
        def add(name, data):
            if isinstance(data, str):
                data = data.encode('utf-8', 'replace')
            data, counts = scrub(data)
            if counts is None or counts:
                changed.append((name, counts))
            archive.writestr(name, data)

        for path in sources:
            code, data, _ = nbt.run("cat '%s'" % path, check=False)
            if code == 0:
                add(path.lstrip('/'), data)
                count += 1
                if path.rsplit('/', 1)[1] in ('sessions.log', 'sessions.log.1'):
                    journal = True
        _, data, _ = nbt.run('uname -a; ls -l %s %s/slot-a %s/slot-b %s; pidin 2>&1 | grep -e native_service -e nbt_ '
                             '-e NmeCmdLine' % (rt, rt, rt, root + PLUGIN_DIR), check=False)
        add('overview.txt', data)
        if journal:
            # both parts once more in one command: read one after the other (above), the journal could be moved to
            # its .1 in between, and the same lines would be counted twice
            _, data, _ = nbt.run("cat '%s/sessions.log.1' '%s/sessions.log' 2>/dev/null; true" % (rt, rt), check=False)
            add('summary.txt', sessions_summary(data.decode('utf-8', 'replace')))
        lines = ['What was changed in the files of this zip before they were saved (on the PC; the head unit keeps',
                 'its files as they are). A filter of shapes: please look through the files before posting them.', '']
        for name, counts in changed:
            if counts is None:
                lines.append('%s: not text, saved as it is' % name)
            else:
                places += sum(counts.values())
                lines.append('%s: %s' % (name, ', '.join('%s x%d' % item for item in sorted(counts.items()))))
        if not changed:
            lines.append('nothing')
        archive.writestr('privacy.txt', '\n'.join(lines) + '\n')
    log('%d files saved: %s' % (count, target_zip))
    log(tr('privacy_done') % places)


def _enet_source(nbt_host):
    """Local 169.254.x.x address facing the NBT (None if the route points elsewhere, e.g. a VPN), so direct ENET
    packets leave through the ENET adapter rather than Wi-Fi."""
    try:
        probe = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        probe.connect((nbt_host, 9))
        ip = probe.getsockname()[0]
        probe.close()
        if ip.startswith('169.254.'):
            return ip
    except OSError:
        pass
    return None


def _discover_gateway(source, timeout=4.0):
    """HSFZ identification broadcast on UDP 6811 -> gateway IP, or None."""
    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    sock.setsockopt(socket.SOL_SOCKET, socket.SO_BROADCAST, 1)
    if source:
        try:
            sock.bind((source, 0))
        except OSError:
            pass
    sock.settimeout(timeout)
    try:
        sock.sendto(struct.pack('>IH', 0, 0x0011), ('169.254.255.255', 6811))
        _, addr = sock.recvfrom(512)
        return addr[0]
    except OSError:
        return None
    finally:
        sock.close()


def _recv_exact(sock, n, deadline):
    data = b''
    while len(data) < n:
        remaining = deadline - time.monotonic()
        if remaining <= 0:
            raise ConnectionError('timeout')
        sock.settimeout(remaining)
        try:
            chunk = sock.recv(n - len(data))
        except socket.timeout:
            raise ConnectionError('timeout')
        if not chunk:
            raise ConnectionError('the gateway closed the connection')
        data += chunk
    return data


def reset_from_laptop(host, log, kind=1, timeout=5.0):
    """Fallback reboot when SSH or nbt_reset is unavailable: discover the car's gateway via HSFZ 6811 broadcast and
    send UDS 11 01 (hardReset) for ECU 0x63 to port 6801, matching tools/car/nbt_reset.py."""
    source = _enet_source(host)
    log(tr('gateway_searching'))
    gateway = _discover_gateway(source)
    if not gateway:
        raise InstallError(tr('gateway_none'))
    log(tr('gateway_found') % gateway)
    log(tr('reboot_via_gateway') % gateway)
    try:
        sock = socket.create_connection((gateway, 6801), timeout=timeout,
                                        source_address=(source, 0) if source else None)
    except OSError as exc:
        raise InstallError('cannot reach the gateway %s: %s' % (gateway, exc))
    try:
        payload = bytes([0xF4, 0x63, 0x11, kind])
        frame = struct.pack('>IH', len(payload), 0x0001) + payload
        sock.sendall(frame)
        retries = 0
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            try:
                hdr = _recv_exact(sock, 6, deadline)
                length, ctrl = struct.unpack('>IH', hdr)
                if length > 4096:
                    raise InstallError('invalid HSFZ frame length (%d)' % length)
                body = _recv_exact(sock, length, deadline)
            except ConnectionError:
                break
            if ctrl == 0x0002:                    # gateway ack of our request
                continue
            if ctrl == 0x0012:                    # alive check -> reply with our tester address
                sock.sendall(struct.pack('>IHB', 1, 0x0013, 0xF4))
                continue
            if ctrl != 0x0001 or len(body) < 2:
                continue
            uds = body[2:]
            if uds[:2] == bytes([0x51, kind]):
                log('the head unit accepted the reset (51 %02X), it is rebooting now' % kind)
                return
            if len(uds) >= 3 and uds[0] == 0x7F and uds[1] == 0x11:
                if uds[2] == 0x78:                # responsePending: wait longer
                    deadline = time.monotonic() + timeout
                    continue
                if uds[2] == 0x21 and retries < 3:  # busyRepeatRequest: retry shortly
                    retries += 1
                    time.sleep(0.25)
                    sock.sendall(frame)
                    deadline = time.monotonic() + timeout
                    continue
                raise InstallError('the head unit refused the reset (7F 11 %02X)' % uds[2])
            raise InstallError('unexpected answer from the gateway: %s' % uds.hex(' '))
        raise InstallError('no answer from the gateway')
    finally:
        sock.close()


def ssh_reset(nbt, log):
    """Reboot through nbt_reset on the head unit (UDS 11 01 to 127.0.0.1:6801, with a running-slot attempt refund).
    Returns True on success, False if nbt_reset is not installed yet (exit 127)."""
    log(tr('rebooting'))
    transport = nbt.client.get_transport()
    channel = transport.open_session(timeout=20)
    channel.exec_command("R='%s'; S='%s'; test -x $S/nbt_reset || S=$R/slot-`sed 1q $R/slot 2>/dev/null`; "
                         "test -x $S/nbt_reset || S=$R; test -x $S/nbt_reset || exit 127; "
                         "LD_LIBRARY_PATH=/opt/sys/lib:/lib:/usr/lib $S/nbt_reset"
                         % (RT_DIR, SLOT_LINK))
    deadline = time.monotonic() + 30
    while time.monotonic() < deadline:
        if channel.exit_status_ready():
            code = channel.recv_exit_status()
            if code == 127:
                return False
            if code != 0:
                err = channel.recv_stderr(65536) if channel.recv_stderr_ready() else b''
                out = channel.recv(65536) if channel.recv_ready() else b''
                raise InstallError('nbt_reset failed (%d): %s' % (code, (out + err).decode('utf-8', 'replace')))
            break
        if channel.closed or not transport.is_active():
            break
        time.sleep(0.1)
    return True


def reboot(nbt, log, host=DEFAULT_HOST):
    """Reboot over SSH with nbt_reset and its running-slot attempt refund. Fall back to HSFZ UDS 11 01 over ENET
    through the car's gateway when nbt is None or nbt_reset is unavailable."""
    if nbt is not None:
        if ssh_reset(nbt, log):
            log(tr('rebooted'))
            return
        log(tr('reboot_no_bin'))
    reset_from_laptop(host, log)
    log(tr('rebooted'))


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
    if args.cli == 'credits':
        print(credits_text())
        return
    if args.dry_run and args.cli == 'reboot':
        print('  dry run, no reboot')
        return
    if args.cli == 'reboot' and paramiko is None:
        reboot(None, print, host=args.host)
        return
    if paramiko is None:
        sys.exit(tr('no_paramiko'))
    if not args.dry_run:   # a dry run changes nothing
        cli_consent(args)
    password = None if args.key else getpass.getpass('%s %s@%s: ' % (tr('password'), args.user, args.host))
    if args.cli == 'reboot' and not password and not args.key:
        reboot(None, print, host=args.host)
        return
    nbt = Nbt(args.host, args.port, args.user, password=password, key_file=args.key, dry_run=args.dry_run)
    try:
        if args.dry_run:
            print('DRY RUN: only commands that read are sent; everything else is printed')
        if args.cli == 'logs':
            save_logs(nbt, print, args.output or 'nbt-aa-logs-%s.zip' % time.strftime('%Y%m%d-%H%M%S'),
                      args.root)
        elif args.cli == 'install':
            install(nbt, print, args.root, force=args.force, slot=args.slot)
        elif args.cli == 'reboot':
            reboot(nbt, print, host=args.host)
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
    # the slot to install into (2026-12-06): by default the one not running
    slot_choices = [tr('slot_auto'), 'A', 'B']
    ttk.Label(frame, text=tr('slot')).grid(row=5, column=0, sticky='w', pady=2)
    fields['slot'] = tk.StringVar(value={'a': 'A', 'b': 'B'}.get(args.slot or '', slot_choices[0]))
    ttk.Combobox(frame, textvariable=fields['slot'], values=slot_choices, state='readonly',
                 width=30).grid(row=5, column=1, sticky='w', pady=2)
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
        slot = {'A': 'a', 'B': 'b'}.get(fields['slot'].get())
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
                    install(nbt, log, args.root, slot=slot)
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

    def do_uninstall():
        if messagebox.askyesno(APP_NAME, tr('confirm_uninstall')):
            start('uninstall')

    def do_logs():
        target = filedialog.asksaveasfilename(defaultextension='.zip',
                                              initialfile='nbt-aa-logs-%s.zip' % time.strftime('%Y%m%d-%H%M%S'))
        if target:
            start('logs', target)

    def do_reboot():
        if not messagebox.askyesno(APP_NAME, tr('confirm_reboot')):
            return
        try:
            port = int(fields['port'].get())
        except ValueError:
            messagebox.showerror(tr('error'), 'Port?')
            return
        host, user, password = fields['host'].get().strip(), fields['user'].get().strip(), fields['password'].get()
        use_ssh = paramiko is not None and bool(password or args.key)
        for widget in widgets:
            widget.configure(state='disabled')
        log('--- ' + time.strftime('%H:%M:%S') + ' ' + tr('busy'))

        def work():
            nbt = None
            try:
                if use_ssh:
                    nbt = Nbt(host, port, user, password=password or None, key_file=args.key, log=log)
                reboot(nbt, log, host=host)
            except InstallError as exc:
                log('%s: %s' % (tr('error'), exc))
            except Exception as exc:
                log('%s: %s: %s' % (tr('error'), type(exc).__name__, exc))
            finally:
                if nbt:
                    nbt.close()
                messages.put('\0done')

        threading.Thread(target=work, daemon=True).start()

    for column, (key, command) in enumerate([('install', lambda: start('install')), ('uninstall', do_uninstall),
                                             ('logs', do_logs), ('reboot', do_reboot),
                                             ('credits', lambda: log(credits_text()))]):
        button = ttk.Button(buttons, text=tr(key), command=command)
        button.grid(row=0, column=column, padx=(0, 8))
        widgets.append(button)
    try:
        manifest = json.loads((payload_dir() / 'manifest.json').read_text(encoding='utf-8'))
        log('Package: %s (%d files)' % (manifest.get('version', '?'), len(manifest['files'])))
    except Exception as exc:
        log('%s: payload: %s' % (tr('error'), exc))
    if paramiko is None:
        log(tr('no_paramiko'))
    log(tr('consent_given'))
    pump()
    root.mainloop()


def main():
    parser = argparse.ArgumentParser(description=APP_NAME)
    parser.add_argument('--cli', choices=['install', 'uninstall', 'logs', 'reboot', 'credits'],
                        help='run without a window')
    parser.add_argument('--host', default=DEFAULT_HOST)
    parser.add_argument('--port', type=int, default=22)
    parser.add_argument('--user', default='root')
    parser.add_argument('--output', help='logs: target zip file')
    parser.add_argument('--force', action='store_true', help='install: write every file, also the unchanged ones')
    parser.add_argument('--dry-run', action='store_true',
                        help='send only the commands that read; print the ones that would change something')
    parser.add_argument('--accept-warnings', action='store_true',
                        help='install / uninstall: confirm the safety warnings and the disclaimer (README.md) without '
                             'being asked')
    parser.add_argument('--slot', type=str.lower, choices=['a', 'b'],
                        help='install: into this slot (default: the one not running; the other keeps its version)')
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
