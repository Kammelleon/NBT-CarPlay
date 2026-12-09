#!/usr/bin/env python3
"""NBT Android Auto installer.

Writes the CarPlay / Android Auto package (service + iDrive entry "CarPlay / Android Auto" under ConnectedDrive) to a
BMW NBT head unit over SSH. The user only enters the head unit's IP address and the root password (and, if the search does
not find it, the address of the car's gateway); nothing is stored on the computer.

What it changes on the head unit (and nothing else):
  /var/opt/hmi/data/rw/NbtAndroidAutoRT/        service binaries, certificates, boot.sh, restart.sh, vid.dpi, gateway
                                                (the car's gateway address for "Restart system", if found), the
                                                settings files of the iDrive page, logs/, snapshots/,
                                                carplay/ (iPhone pairing)
  /var/opt/hmi/data/rw/Plugins/NbtAndroidAuto/  HMI plugin (menu entry)
Every file is written as <name>.tmp, read back and compared byte by byte, and only then renamed into place, so a
running HMI never sees a half-written file. Uninstall removes exactly these two directories.

Before anything changes on the head unit the user confirms the safety warnings and the disclaimer: in the window on its
first page, without it by typing "yes" (or --accept-warnings).

GUI:  python3 nbt_aa_installer.py
CLI:  python3 nbt_aa_installer.py --cli install|uninstall|logs|restart|credits|watch|rescue [--host 169.254.199.99]
      [--gateway 169.254.x.x] [--accept-warnings] [--menu-only]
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
import re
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
PAYLOAD_OVERRIDE = None     # development: --payload <dir>


def payload_dir():
    if PAYLOAD_OVERRIDE:
        return Path(PAYLOAD_OVERRIDE)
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
    'credits': ('Credits / Lizenzen', 'Credits / licenses'),
    'restart': ('NBT neu starten', 'Restart NBT'),
    'confirm_restart': ('Das NBT jetzt neu starten? Der Bildschirm wird kurz schwarz, Radio und Navigation sind etwa '
                        'eine Minute weg.',
                        'Restart the NBT now? The screen goes black for a moment, radio and navigation are gone for '
                        'about a minute.'),
    'ask_restart': ('Installiert. Der Menuepunkt erscheint erst nach einem Neustart des NBT. Jetzt neu starten?',
                    'Installed. The menu entry only appears after a restart of the NBT. Restart now?'),
    'ask_restart_removed': ('Entfernt. Der Menuepunkt verschwindet erst nach einem Neustart des NBT. Jetzt neu starten?',
                            'Removed. The menu entry only disappears after a restart of the NBT. Restart now?'),
    'restart_sending': ('Sende den Neustart direkt an das Gateway %s ...',
                        'Sending the restart straight to the gateway %s ...'),
    'restart_no_gateway': ('Das Gateway %s ist nicht erreichbar (%s). Stimmt die Adresse, ist die Zuendung an?',
                           'The gateway %s cannot be reached (%s). Is the address right, is the ignition on?'),
    'restart_refused': ('Das NBT hat den Neustart abgelehnt (Antwort 7F 11 %02X).',
                        'The NBT refused the restart (answer 7F 11 %02X).'),
    'restart_no_answer': ('Das Gateway %s hat den Neustart nicht bestaetigt.',
                          'The gateway %s did not confirm the restart.'),
    'done_restart': ('Das NBT startet neu.', 'The NBT is restarting.'),
    'guard_was': ('HINWEIS: Der Neustart-Schutz hatte den automatischen Start abgeschaltet (%s). Das NBT war mehrmals '
                  'kurz nach dem Start des Dienstes neu gestartet. Der Schutz ist jetzt zurueckgesetzt. Tritt es wieder '
                  'auf: Telefon abstecken und die Diagnose-Logs melden.',
                  'NOTE: the restart guard had switched the automatic start off (%s). The head unit had restarted '
                  'several times shortly after the service started. The guard is reset now. If it happens again: '
                  'unplug the phone and report the diagnostic logs.'),
    'version_unknown': ('unbekannt (steht nicht mehr im Systemlog; nach einem NBT-Neustart steht sie wieder drin)',
                        'unknown (no longer in the system log; it is there again after a restart of the NBT)'),
    'clock_wrong': ('WARNUNG: Die Uhr des NBT steht auf %s. Mit falschem Datum bricht Android Auto die Verbindung zum '
                    'Telefon ab. Bitte Datum und Uhrzeit im iDrive einstellen.',
                    'WARNING: the clock of the NBT is at %s. With a wrong date Android Auto drops the connection to '
                    'the phone. Please set the date and time in iDrive.'),
    'intro': ('Laptop per Ethernet (ENET) mit dem Auto verbinden, Zuendung an, IP und root-Passwort eingeben.',
              'Connect the laptop to the car via Ethernet (ENET), ignition on, enter IP and root password.'),
    'confirm_uninstall': ('Android Auto wirklich vom NBT entfernen?', 'Really remove Android Auto from the NBT?'),
    'old_package': ('Auf dem NBT liegt ein Paket von 2026.11.28 oder aelter (%s). Dieses Paket hat andere Dateien und '
                    'einen anderen Menueplatz: bitte zuerst "Deinstallieren", das NBT neu starten und dann noch einmal '
                    '"Installieren / Aktualisieren". Es wurde nichts geschrieben.',
                    'The head unit has a package of 2026.11.28 or older (%s). This package has other files and another '
                    'menu place: please click "Uninstall" first, restart the NBT and then click "Install / Update" '
                    'again. Nothing was written.'),
    'done_install': ('Fertig. Jetzt das NBT neu starten (Knopf "NBT neu starten"). Danach im iDrive: %s.',
                     'Done. Now restart the NBT ("Restart NBT" button). Then in iDrive: %s.'),
    'done_uninstall': ('Entfernt. Nach dem naechsten Neustart des NBT ist der Menuepunkt weg.',
                       'Removed. The menu entry is gone after the next restart of the NBT.'),
    'busy': ('Bitte warten ...', 'Please wait ...'),
    'menu_only': ('Erste Installation in Schritten: nur der Menuepunkt, Dienst aus',
                  'First installation in steps: menu entry only, service off'),
    'watch': ('Nach Neustart beobachten', 'Watch after restart'),
    'rescue': ('Notfall: Paket abschalten', 'Emergency: switch package off'),
    'confirm_rescue': ('Das Paket abschalten (Dienst und Menuepunkt)? Der Installer versucht bis zu 15 Minuten lang, '
                       'sich anzumelden, auch wenn das NBT immer wieder neu startet. Wieder einschalten: '
                       '"Installieren / Aktualisieren".',
                       'Switch the package off (service and menu entry)? The installer keeps trying to log in for up '
                       'to 15 minutes, also while the NBT restarts again and again. On again: "Install / Update".'),
    'done_step1': ('Schritt 1 fertig: Der Menuepunkt ist installiert, der Dienst bleibt AUS (kein Telefon wird '
                   'angesprochen). Jetzt: 1. "NBT neu starten", 2. "Nach Neustart beobachten" (3 Minuten), 3. im iDrive '
                   'nachsehen: %s. Ist alles ruhig, das Telefon abstecken und "Installieren / Aktualisieren" OHNE den '
                   'Haken ausfuehren (Schritt 2), wieder neu starten und beobachten. Erst danach das Telefon anstecken.',
                   'Step 1 done: the menu entry is installed, the service stays OFF (no phone is talked to). Now: '
                   '1. "Restart NBT", 2. "Watch after restart" (3 minutes), 3. look in iDrive: %s. If all is calm, '
                   'unplug the phone and run "Install / Update" WITHOUT the tick (step 2), restart and watch again. '
                   'Only then plug in the phone.'),
    'idrive_same': ('iDrive-Dateien: wie im Testauto (die zwei Bibliotheken nach Pruefsumme, HmiMain3D nur nach '
                    'Groesse).',
                    'iDrive files: as in the test car (the two libraries by checksum, HmiMain3D by size only).'),
    'idrive_partly': ('iDrive-Dateien: %d von %d konnten verglichen werden und sind wie im Testauto; der Rest war '
                      'nicht lesbar.',
                      'iDrive files: %d of %d could be compared and are as in the test car; the rest could not be '
                      'read.'),
    'stick_in': ('Im Auto steckt ein USB-Stick mit der Datei NBTAAOFF: er schaltet das Paket aus. Stick abziehen, '
                 'dann noch einmal "Installieren / Aktualisieren". Es wurde nichts geschrieben.',
                 'A USB stick with the file NBTAAOFF is plugged into the car: it switches the package off. Take it '
                 'out, then click "Install / Update" again. Nothing was written.'),
    'manifest_gone': ('Das Manifest des Menuepunkts ist nach dem Schreiben wieder verschwunden. Steckt ein USB-Stick '
                      'mit der Datei NBTAAOFF im Auto? Stick abziehen und noch einmal "Installieren / Aktualisieren".',
                      'The menu entry\'s manifest is gone again after it was written. Is a USB stick with the file '
                      'NBTAAOFF plugged into the car? Take it out and click "Install / Update" again.'),
    'watch_plugin_yes': ('Der Menuepunkt wurde in diesem Start des NBT von iDrive geladen (sein Log ist da).',
                         'The menu entry was loaded by iDrive in this start of the NBT (its log is there).'),
    'watch_plugin_no': ('HINWEIS: Der Menuepunkt wurde in diesem Start des NBT NICHT geladen (kein Log des Plugins). '
                        'Entweder wurde das NBT seit der Installation nicht neu gestartet, oder iDrive hat ihn nicht '
                        'geladen. Das "RUHIG" sagt dann nichts ueber den Menuepunkt.',
                        'NOTE: the menu entry was NOT loaded in this start of the NBT (no plugin log). Either the NBT '
                        'was not restarted since the installation, or iDrive did not load it. This "CALM" then says '
                        'nothing about the menu entry.'),
    'idrive_other': ('iDrive-Dateien: NICHT dieselben wie im Testauto (%s). Das heisst nicht, dass es nicht geht; '
                     'auf diesem Stand wurde der Menuepunkt aber nicht vom Autor getestet. Empfohlen: die erste '
                     'Installation in Schritten.',
                     'iDrive files: NOT the same as in the test car (%s). That does not mean it will not work, but '
                     'the author has not tested the menu entry on this build. Recommended: the first installation '
                     'in steps.'),
    'idrive_unknown': ('iDrive-Dateien: konnten nicht verglichen werden.', 'iDrive files: could not be compared.'),
    'watch_start': ('Beobachte das NBT: es soll %d Sekunden am Stueck erreichbar bleiben, mit demselben iDrive-Prozess. '
                    'Es wird nur gelesen.',
                    'Watching the NBT: it has to stay reachable for %d seconds in a row, with the same iDrive process. '
                    'Nothing is written.'),
    'watch_down': ('  %s  nicht erreichbar (Verbindung verloren: %d mal)',
                   '  %s  not reachable (connection lost: %d times)'),
    'watch_up': ('  %s  erreichbar, iDrive-Prozess %s', '  %s  reachable, iDrive process %s'),
    'watch_idrive': ('  %s  iDrive ist neu gestartet (Prozess %s -> %s), das NBT selbst nicht',
                     '  %s  iDrive restarted (process %s -> %s), the NBT itself did not'),
    'watch_calm': ('  %s  ruhig seit %d s', '  %s  calm for %d s'),
    'watch_ok': ('RUHIG: %d Sekunden am Stueck erreichbar, iDrive-Prozess unveraendert. Verbindung verloren: %d mal '
                 '(einmal ist der Neustart selbst), iDrive allein neu gestartet: %d mal.',
                 'CALM: reachable for %d seconds in a row, iDrive process unchanged. Connection lost: %d times (once '
                 'is the restart itself), iDrive restarted on its own: %d times.'),
    'watch_bad': ('NICHT RUHIG: Verbindung verloren %d mal, iDrive allein neu gestartet %d mal. Startet das NBT immer '
                  'wieder neu: Telefon abstecken und "Notfall: Paket abschalten".',
                  'NOT CALM: connection lost %d times, iDrive restarted on its own %d times. If the NBT restarts again '
                  'and again: unplug the phone and click "Emergency: switch package off".'),
    'rescue_start': ('Notfall: versuche bis zu %d Minuten lang, mich anzumelden und das Paket abzuschalten. Telefon '
                     'abstecken.',
                     'Emergency: trying for up to %d minutes to log in and switch the package off. Unplug the phone.'),
    'rescue_sent': ('  %s  angemeldet, Abschalten geschrieben; pruefe, ob es bleibt ...',
                    '  %s  logged in, switch-off written; checking that it stays ...'),
    'rescue_ok': ('ABGESCHALTET: Die Datei "disabled" ist da und das Manifest des Menuepunkts liegt nicht mehr im '
                  'Plugin-Ordner. Ab dem naechsten Start des NBT startet das Startskript nichts mehr, und iDrive '
                  'sollte den Menuepunkt nicht mehr laden (nicht im Auto getestet). Wieder einschalten: einen '
                  'NBTAAOFF-Stick abziehen, dann "Installieren / Aktualisieren".',
                  'SWITCHED OFF: the file "disabled" is there and the menu entry\'s manifest is out of the plugin '
                  'folder. From the next start of the NBT on the start script starts nothing, and iDrive should no '
                  'longer load the menu entry (not car-tested). On again: take any NBTAAOFF stick out, then '
                  '"Install / Update".'),
    'privacy_done': ('Vor dem Speichern gefiltert (Adressen, Telefonname, Seriennummern): %d Stellen, siehe '
                     'privacy.txt im Zip. Bitte das Zip vor dem Veroeffentlichen trotzdem durchsehen.',
                     'Filtered before saving (addresses, phone name, serial numbers): %d places, see '
                     'privacy.txt in the zip. Please still look through the zip before posting it.'),
    'rescue_running': ('HINWEIS: Der Dienst laeuft in diesem Start des NBT noch; nach dem naechsten Neustart ist er '
                       'weg.',
                       'NOTE: the service is still running in this start of the NBT; it is gone after the next '
                       'restart.'),
    'rescue_no_manifest': ('HINWEIS: Es gab kein Manifest zum Weglegen (der Menuepunkt war nicht installiert oder '
                           'schon abgeschaltet).',
                           'NOTE: there was no manifest to set aside (the menu entry was not installed or was '
                           'already switched off).'),
    'rescue_failed_write': ('NICHT abgeschaltet: %d Anmeldungen gelangen, aber das Abschalten blieb in %d Minuten '
                            'nicht stehen. Letzte Ausgabe des NBT: %s',
                            'NOT switched off: %d logins worked, but the switch-off did not stay within %d minutes. '
                            'Last output of the NBT: %s'),
    'rescue_failed': ('NICHT abgeschaltet: in %d Minuten gelang keine Anmeldung, die lange genug hielt (%d Versuche). '
                      'Kabel, IP-Adresse und Zuendung pruefen und noch einmal versuchen.',
                      'NOT switched off: in %d minutes no login lasted long enough (%d attempts). Check the cable, the '
                      'IP address and the ignition and try again.'),
    'gateway_found': ('Gateway des Autos gefunden und gespeichert (fuer "NBT neu starten"): %s',
                      'Found and stored the gateway of the car (for "Restart NBT"): %s'),
    'gateway_missing': ('Gateway des Autos nicht gefunden: "NBT neu starten" auf der Seite geht erst, wenn seine '
                        'IP-Adresse eingetragen ist. Dazu die Adresse oben ins Feld "Gateway" schreiben (zeigen z. B. '
                        'ISTA oder der SSH-Patcher an) und noch einmal installieren.',
                        'The gateway of the car was not found: "Restart NBT" on the page only works once its IP '
                        'address is set. Enter it in the "Gateway" field above (shown e.g. by ISTA or the SSH '
                        'patcher) and install again.'),
    'gateway': ('Gateway (fuer "NBT neu starten")', 'Gateway (for "Restart NBT")'),
    'gateway_search': ('Suchen', 'Search'),
    'gateway_searching': ('Suche das Gateway des Autos ...', 'Searching for the gateway of the car ...'),
    'gateway_search_found': ('Gateway gefunden: %s', 'Gateway found: %s'),
    'gateway_search_none': ('Kein Gateway gefunden. Ist das Kabel am Auto und die Zuendung an? Die Adresse kann auch '
                            'von Hand eingetragen werden.',
                            'No gateway found. Is the cable in the car and the ignition on? The address can also be '
                            'entered by hand.'),
    'gateway_bad': ('Die Gateway-Adresse ist keine IPv4-Adresse: %s', 'The gateway address is not an IPv4 address: %s'),
    'gateway_stored': ('Gateway gespeichert (fuer "NBT neu starten"): %s', 'Stored the gateway (for "Restart NBT"): %s'),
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


class LoginError(InstallError):
    """Wrong user or password: trying again does not help."""


# --------------------------------------------------------------------------------------------------------------------
# SSH access (exec channels only: the NBT's sshd has no reliable SFTP)
def login_rejected(exc):
    """True when the head unit answered "no" to the login (wrong user or password). paramiko 3.5 raises the same
    AuthenticationException when the login timed out ("Authentication timeout.") or the connection went away in the
    middle of it ("Authentication failed: transport shut down or saw EOF", auth_handler.py), which is what a head unit
    that restarts does: those are worth another try."""
    return type(exc).__name__ == 'BadAuthenticationType' or str(exc).strip() == 'Authentication failed.'


class Nbt:
    HANG_MARGIN = 25    # seconds on top of a command's timeout before a quick connection is closed, see run()

    def __init__(self, host, port, user, password=None, key_file=None, log=print, quick=False):
        # quick: shorter waits, for watch() and rescue(), which try again and again while the head unit restarts
        self.log = log
        self.quick = quick
        self.client = paramiko.SSHClient()
        # Lay users cannot verify host keys; the link is a direct cable to the car. The fingerprint is logged.
        self.client.set_missing_host_key_policy(paramiko.AutoAddPolicy())
        try:
            pkey = paramiko.RSAKey.from_private_key_file(key_file) if key_file else None
            self.client.connect(host, port=port, username=user, password=password, pkey=pkey,
                                disabled_algorithms={'pubkeys': ['rsa-sha2-512', 'rsa-sha2-256']} if pkey else None,
                                look_for_keys=False, allow_agent=False, timeout=5 if quick else 20,
                                banner_timeout=20 if quick else 60, auth_timeout=20 if quick else 60)
        except paramiko.AuthenticationException as exc:
            self.client.close()
            if login_rejected(exc):
                raise LoginError('Login failed: wrong user or password.' if not GERMAN else
                                 'Anmeldung fehlgeschlagen: Benutzer oder Passwort falsch.')
            raise InstallError('SSH error: %s' % exc)
        except paramiko.SSHException as exc:
            self.client.close()
            if 'host key' in str(exc).lower():
                raise InstallError('The NBT only offers ssh-rsa host keys, which paramiko %s no longer supports. '
                                   'Use paramiko 3.x: pip install "paramiko>=3.4,<4"' % paramiko.__version__)
            raise InstallError('SSH error: %s' % exc)
        except (socket.timeout, OSError) as exc:
            self.client.close()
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
        if not self.quick:
            return self._run(command, stdin, timeout, check)
        # Quick connections (watch, rescue): paramiko waits without a limit for the head unit to accept a command
        # (Channel.exec_command -> _wait_for_event), so a head unit that resets at that moment would hold the attempt
        # until the computer's network gives up. Closing the connection ends that wait with an error.
        guard = threading.Timer(timeout + self.HANG_MARGIN, self.client.close)
        guard.daemon = True
        guard.start()
        try:
            return self._run(command, stdin, timeout, check)
        finally:
            guard.cancel()

    def _run(self, command, stdin=b'', timeout=120, check=True):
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


def versions(nbt, log, root=''):
    """What the head unit is: software versions and its clock, logged and returned as text for the diagnostic zip.
    Only reads. Most "menu entry missing" reports came without the NBT version, and a clock at 1 January 2000 (two
    users) makes Android Auto's TLS fail."""
    _, out, _ = nbt.run("echo \"@date `date`\"; echo \"@year `date +%%Y`\"; echo '--- sloginfo: Application Version'; "
                        "sloginfo 2>/dev/null | grep 'Application Version' | sed 3q; "
                        "echo '--- %s/opt/hmi/data/ro/version.txt'; cat '%s/opt/hmi/data/ro/version.txt' 2>&1; "
                        "echo '--- ls %s/opt/hmi'; ls '%s/opt/hmi' 2>&1; echo '--- uname -a'; uname -a"
                        % (root, root, root, root), check=False)
    text = out.decode('utf-8', 'replace')
    found = re.search(r'Application Version:\s*(\S+)', text)
    hmi = re.search(r'version\.txt\n(.*?)\n--- ls', text, re.S)
    hmi = ' '.join(hmi.group(1).split())[:160] if hmi else '?'
    date = re.search(r'^@date (.*)$', text, re.M)
    year = re.search(r'^@year (\d{4})', text, re.M)
    lines = ['NBT version: ' + (found.group(1) if found else tr('version_unknown')),
             'HMI version: ' + hmi,
             'NBT clock:   ' + (date.group(1).strip() if date else '?')]
    if year and int(year.group(1)) < 2020:
        lines.append(tr('clock_wrong') % date.group(1).strip())
    for line in lines:
        log(line)
    return '\n'.join(lines) + '\n\n' + text


# The iDrive program and the two libraries the menu entry (libNbtAndroidAuto.so) is built against and loaded into
# (src/idrive/nbt_image_abi.hpp: "checked against this vehicle's CoreFramework library"; scripts/build_qnx.py links
# -lAppFramework.A -lCoreFramework.A), as on the test car: size, and the sum the POSIX cksum program prints (None: no
# copy of the file as it lies on the head unit, where HmiMain3D is packed). Compared and reported, nothing is refused.
# The head unit has /bin/cksum; that it prints the POSIX sum is NOT car-tested, so the size is compared on its own.
TEST_CAR_FILES = [
    ('/opt/hmi/bin/zipped/HmiMain3D', 10431223, None),
    ('/opt/hmi/lib/libAppFramework.A.so', 39392, 3025422163),
    ('/opt/hmi/lib/libCoreFramework.A.so', 83020, 3231493398),
]


def idrive_files(nbt, log, root=''):
    """Size and checksum of the iDrive files the menu entry depends on, compared with the test car's. Only reads.
    Logs one line with the result and returns the details as text for the diagnostic zip."""
    command = '; '.join("cksum '%s%s' 2>&1" % (root, path) for path, _, _ in TEST_CAR_FILES)
    try:
        _, out, _ = nbt.run(command, check=False, timeout=120)
    except Exception as exc:   # only information: whatever goes wrong here must not end an installation
        log(tr('idrive_unknown'))
        return 'cksum: %s: %s\n' % (type(exc).__name__, exc)
    text = out.decode('utf-8', 'replace')
    lines, same, other = [], 0, []
    for path, size, crc in TEST_CAR_FILES:
        # QNX prints "%10lu %10lu %s": a short checksum has spaces in front
        found = re.search(r'^[ \t]*(\d+)[ \t]+(\d+)[ \t]+%s[ \t\r]*$' % re.escape(root + path), text, re.M)
        if not found:
            lines.append('%-40s not read' % path)
            continue
        got_crc, got_size = int(found.group(1)), int(found.group(2))
        if got_size != size:
            verdict = 'OTHER SIZE (test car: %d)' % size
        elif crc is not None and got_crc != crc:
            verdict = 'same size, OTHER CHECKSUM (test car: %d)' % crc
        else:
            verdict = 'as in the test car' if crc is not None else 'same size as in the test car'
        if 'OTHER' in verdict:
            other.append(path.split('/')[-1])
        else:
            same += 1
        lines.append('%-40s %10d bytes  cksum %10d  %s' % (path, got_size, got_crc, verdict))
    if other:
        log(tr('idrive_other') % ', '.join(other))
    elif same == len(TEST_CAR_FILES):
        log(tr('idrive_same'))
    elif same:
        log(tr('idrive_partly') % (same, len(TEST_CAR_FILES)))
    else:
        log(tr('idrive_unknown'))
    return '\n'.join(lines) + '\n\n' + text


def idrive_pid(nbt):
    """The process number of iDrive (HmiMain3D), None if it does not run. "pidin -p <name> arg" as boot.sh uses it;
    its line on the test car: "  155697 /opt/hmi/bin/zipped/HmiMain3D -c -ro ..."."""
    _, out, _ = nbt.run('pidin -p HmiMain3D arg', check=False, timeout=15)
    found = re.search(r'^\s*(\d+)\s+\S*HmiMain3D\b', out.decode('utf-8', 'replace'), re.M)
    return int(found.group(1)) if found else None


def watch(connect, log, calm=180, limit=900, pause=time.sleep, clock=time.monotonic):
    """After a restart of the head unit: does it stay reachable, with the same iDrive process, for `calm` seconds in a
    row? connect() returns a logged-in Nbt or raises InstallError. Only reads (one pidin every 5 s, and at the end a
    look whether the plugin's log is there). Returns True when it was calm, False when not within `limit` seconds or
    when it clearly keeps restarting. It cannot see what is on the screen, and it does not know whether the head unit
    was restarted at all: it says whether the plugin was loaded in this start (its log is in RAM, /fs/ram3)."""
    log(tr('watch_start') % calm)
    start = clock()
    nbt = None
    pid = None          # the iDrive process of the calm stretch that is running
    since = None        # its begin
    known = None        # the last iDrive process seen on this connection, also across a moment without iDrive
    last = None         # when the last sample was taken
    lost = alone = 0    # connections lost; iDrive restarts while the connection stayed
    told = 0
    try:
        while clock() - start < limit:
            stamp = time.strftime('%H:%M:%S')
            try:
                if nbt is None:
                    nbt = connect()
                now = idrive_pid(nbt)
            except LoginError:
                raise
            except Exception:
                if nbt is not None:
                    lost += 1
                    try:
                        nbt.close()
                    except Exception:
                        pass
                    nbt = None
                    log(tr('watch_down') % (stamp, lost))
                pid = since = known = last = None
                if lost >= 3:
                    break
                pause(2)
                continue
            if last is not None and clock() - last > 30:
                pid = since = None               # a long gap between two looks (computer asleep): not "in a row"
            last = clock()
            if now is None:                      # logged in, iDrive not (yet) there
                pid = since = None
            elif now != pid:
                if known is not None and now != known:
                    alone += 1
                    log(tr('watch_idrive') % (stamp, known, now))
                    if alone >= 2:
                        break
                else:
                    log(tr('watch_up') % (stamp, now))
                pid, since, told, known = now, clock(), 0, now
            else:
                quiet = int(clock() - since)
                if quiet >= calm:
                    log(tr('watch_ok') % (quiet, lost, alone))
                    try:
                        loaded = nbt.run('test -s /fs/ram3/nbt-aa-plugin.log', check=False, timeout=15)[0] == 0
                        log(tr('watch_plugin_yes' if loaded else 'watch_plugin_no'))
                    except Exception:
                        pass
                    return True
                if quiet // 30 > told:
                    told = quiet // 30
                    log(tr('watch_calm') % (stamp, quiet))
            pause(5)
    finally:
        if nbt is not None:
            try:
                nbt.close()
            except Exception:
                pass
    log(tr('watch_bad') % (lost, alone))
    return False


def rescue_commands(root=''):
    """(switch off, check) as shell commands. Off: the file "disabled" (boot.sh then starts nothing), the plugin's
    manifest moved out of the plugin folder (as boot.sh does for a USB stick with NBTAAOFF: iDrive finds plugins by
    their ".manifest" file, so it does not load the menu entry at its next start), and the running service stopped
    the way uninstall() stops it. One command line, so one login that lasts a moment is enough."""
    rt, plugin = root + RT_DIR, root + PLUGIN_DIR
    off = ("mkdir -p '%s'; touch '%s/disabled'; test -f '%s/NbtAndroidAuto.manifest' && "
           "mv '%s/NbtAndroidAuto.manifest' '%s/manifest.off'" % (rt, rt, plugin, plugin, rt))
    if not root:
        off += '; slay -f -Q -s TERM native_service; slay -f -Q -s TERM nbt_cluster'
    check = "test -e '%s/disabled' -a ! -e '%s/NbtAndroidAuto.manifest'" % (rt, plugin)
    return off + '; true', check


def rescue(connect, log, root='', limit=900, hold=5, pause=time.sleep, clock=time.monotonic):
    """A head unit that restarts again and again, too fast for a person to type a command (GitHub #82): keep trying to
    log in and switch the package off with the first login that works. Returns True once the switch-off was seen
    again `hold` seconds after it was written, or at a later login (the head unit has no "sync" program, so a reset
    right after the write may still lose it; then the next login writes it again). Everything ends after `limit`
    seconds, also when logins work and the write does not. Nothing is deleted."""
    log(tr('rescue_start') % (limit // 60))
    off, check = rescue_commands(root)
    start = clock()
    written = None      # when the switch-off was last written
    tries = logins = 0
    answer = ''         # what the head unit printed for the last switch-off command
    while clock() - start < limit:
        tries += 1
        nbt = None
        try:
            nbt = connect()
            logins += 1
            while clock() - start < limit:
                if written is not None and clock() - written >= hold and nbt.run(check, check=False, timeout=15)[0] == 0:
                    log(tr('rescue_ok'))
                    try:    # what else is true right now, as information
                        if nbt.run("test -f '%s/manifest.off'" % (root + RT_DIR), check=False, timeout=15)[0] != 0:
                            log(tr('rescue_no_manifest'))
                        if not root and b'native_service' in nbt.run('pidin -p native_service arg', check=False,
                                                                     timeout=15)[1]:
                            log(tr('rescue_running'))
                    except Exception:
                        pass
                    return True
                if written is None or nbt.run(check, check=False, timeout=15)[0] != 0:
                    _, out, err = nbt.run(off, check=False, timeout=30)
                    answer = ' '.join((out + err).decode('utf-8', 'replace').split())[:300]
                    written = clock()
                    log(tr('rescue_sent') % time.strftime('%H:%M:%S'))
                pause(hold)
        except LoginError:
            raise
        except Exception:
            pause(1)
        finally:
            if nbt is not None:
                try:
                    nbt.close()
                except Exception:
                    pass
    if logins:
        log(tr('rescue_failed_write') % (logins, limit // 60, answer or '-'))
    else:
        log(tr('rescue_failed') % (limit // 60, tries))
    return False


def reset_head_unit(gateway, timeout=5.0):
    """Restart of the head unit from this computer: UDS 11 01 (hardReset) to the head unit (0x63) through the HSFZ port
    6801 of the car's gateway. The same request as the page's "Restart NBT" (nbt_reset on the head unit,
    src/idrive/reboot/nbt_reset.c) and Tool32's STEUERGERAETE_RESET; nothing has to be installed on the head unit for
    it, and no login is needed. Never /sbin/shutdown: that locks the boot until the battery is disconnected."""
    def exact(sock, count):
        data = b''
        while len(data) < count:
            piece = sock.recv(count - len(data))
            if not piece:
                raise ConnectionError('connection closed')
            data += piece
        return data

    request = struct.pack('>IH', 4, 0x0001) + bytes((0xF4, 0x63, 0x11, 0x01))   # tester F4 -> head unit 63
    try:
        with socket.create_connection((gateway, 6801), timeout=timeout) as sock:
            sock.settimeout(timeout)
            sock.sendall(request)
            for _ in range(8):
                length, control = struct.unpack('>IH', exact(sock, 6))
                if length < 2 or length > 256:
                    break
                body = exact(sock, length)
                if control == 0x0002:                       # the gateway's ack of our request
                    continue
                if length >= 4 and body[2:4] == b'\x51\x01':
                    return                                  # accepted, the head unit reboots
                if length >= 5 and body[2:4] == b'\x7f\x11':
                    if body[4] == 0x78:                     # responsePending
                        continue
                    raise InstallError(tr('restart_refused') % body[4])
                break
    except OSError as exc:                                  # no route, refused, timeout, closed
        raise InstallError(tr('restart_no_gateway') % (gateway, exc))
    raise InstallError(tr('restart_no_answer') % gateway)


def stored_gateway(nbt, root=''):
    """The gateway address the installer stored on the head unit, '' if there is none."""
    _, out, _ = nbt.run("cat '%s/gateway'" % (root + RT_DIR), check=False)
    try:
        return checked_gateway(out.decode('ascii', 'replace'))
    except InstallError:
        return ''


def restart(host, log, gateway='', stored=None):
    """"Restart NBT": the gateway from the field, else searched from this computer, else stored() (the address kept
    on the head unit, which needs the login), then the reset straight to the gateway. Works with nothing installed."""
    if not gateway:
        log(tr('gateway_searching'))
        gateway = find_gateway(host)
    if not gateway and stored:
        gateway = stored()
    if not gateway:
        raise InstallError(tr('gateway_search_none'))
    log(tr('restart_sending') % gateway)
    reset_head_unit(gateway)
    log(tr('done_restart'))


def find_gateway(nbt_host, timeout=3.0):
    """IP address of the car's gateway (ZGW), or None: HSFZ vehicle identification, a UDP broadcast to port 6811 on
    the ENET link. The page's "Restart NBT" sends its reset through the gateway, and the head unit cannot find it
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


def stick_in(nbt, root=''):
    """Is a USB stick with the file NBTAAOFF mounted right now? The same places and names as boot.sh's stick_off()."""
    names = '[Nn][Bb][Tt][Aa][Aa][Oo][Ff][Ff]*'
    look = ("for f in '%s'/fs/usb*/%s '%s'/mnt/umass*/%s; do if test -f \"$f\"; then exit 0; fi; done; exit 1"
            % (root, names, root, names))
    return nbt.run(look, check=False)[0] == 0


def still_on(nbt, root, menu_only):
    """The end of an installation against the emergency switch (boot.sh's switch_off for a USB stick with NBTAAOFF:
    it writes "disabled", then moves the manifest away; it looks for the stick every 5 s). The switch has the last
    word. It is taken as asked for when the stick is there now (also if boot.sh acted before the new manifest was
    written, which no look at the files could tell from the switch-off an installation is there to undo), when the
    manifest is gone, or when "disabled" is back after a normal run removed it. Then the package is switched off the
    way the switch does it ("disabled" written, the manifest set aside) and the installation ends with an error
    instead of "Done"."""
    rt, plugin = root + RT_DIR, root + PLUGIN_DIR
    there = "test -f '%s/NbtAndroidAuto.manifest'" % plugin
    if not menu_only:
        there += " -a ! -e '%s/disabled'" % rt
    if stick_in(nbt, root) or nbt.run(there, check=False)[0] != 0:
        nbt.run("touch '%s/disabled'; if test -f '%s/NbtAndroidAuto.manifest'; then "
                "mv '%s/NbtAndroidAuto.manifest' '%s/manifest.off'; fi" % (rt, plugin, plugin, rt), check=False)
        raise InstallError(tr('manifest_gone'))


def install(nbt, log, root='', gateway='', menu_only=False):
    """menu_only: the first step of an installation in steps on a head unit of unknown kind. Everything is written, but
    the file "disabled" is there before the first file and stays: iDrive loads the menu entry, boot.sh starts no
    service (it ends at "disabled"; the restart guard and the hands-free library link are not reached with the
    default settings). A normal run afterwards is the second step."""
    manifest = load_manifest()
    log('Package %s, %d files' % (manifest.get('version', '?'), len(manifest['files'])))
    # Two looks before anything is written (preflight() below already makes the folders and a test file), because
    # both answers promise that nothing was written.
    # The package up to 2026.11.28 (sound as a Bluetooth music device: iap.sh) has other programs, settings files and
    # another menu place. This one has only been installed on a head unit without it, so it does not go on top of it.
    if nbt.run("test -f '%s/iap.sh'" % (root + RT_DIR), check=False)[0] == 0:
        _, old, _ = nbt.run("cat '%s/VERSION'" % (root + RT_DIR), check=False)
        raise InstallError(tr('old_package') % (old.decode('ascii', 'replace').strip() or '?'))
    # the emergency switch is plugged in: it would switch off what is being installed (boot.sh, every 5 s)
    if stick_in(nbt, root):
        raise InstallError(tr('stick_in'))
    preflight(nbt, log, root)
    versions(nbt, log, root)
    idrive_files(nbt, log, root)
    nbt.run("chmod 700 '%s'" % (root + RT_DIR))
    if menu_only:
        nbt.run("touch '%s/disabled'" % (root + RT_DIR))
    # the manifest of the plugin goes last: the HMI must never see a half package
    files = sorted(manifest['files'], key=lambda e: e['target'].endswith('.manifest'))
    for entry in files:
        target = root + entry['target']
        log('  write %-46s %8d bytes' % (entry['target'].split('/')[-1], len(entry['data'])))
        nbt.put(entry['data'], target, entry['mode'])
    dpi = root + RT_DIR + '/vid.dpi'
    nbt.run("test -f '%s' || echo 100 > '%s'" % (dpi, dpi))
    if not menu_only:
        nbt.run("rm -f '%s/disabled'" % (root + RT_DIR))
    # The manifest must still be where it was just written: a USB stick with NBTAAOFF that is plugged in makes the start
    # script move it away again (and write "disabled") while this runs.
    still_on(nbt, root, menu_only)
    # the manifest that the emergency switch (USB stick with NBTAAOFF, or "Emergency: switch package off") set aside
    # earlier: the package's own is in place again. One command line with the look, so a switch-off that comes right
    # now keeps the copy it has just set aside.
    nbt.run("test -f '%s/NbtAndroidAuto.manifest' && rm -f '%s/manifest.off'" % (root + PLUGIN_DIR, root + RT_DIR),
            check=False)
    # the restart guard of boot.sh ("<fast starts> <starts skipped>"): an install / update gives it a fresh start
    _, guard, _ = nbt.run("cat '%s/boot.guard'" % (root + RT_DIR), check=False)
    guard = guard.decode('ascii', 'replace').split()
    if len(guard) == 2 and guard[1].isdigit() and int(guard[1]) > 0:
        log(tr('guard_was') % ' '.join(guard))
    nbt.run("rm -f '%s/boot.guard'" % (root + RT_DIR))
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
    still_on(nbt, root, menu_only)      # once more: the switch may have come after the look above
    log(tr('done_step1' if menu_only else 'done_install') % menu_place(files))


def menu_place(files):
    """Where iDrive shows the entry, from the plugin description in the package: its menu and its name."""
    for entry in files:
        if entry['target'].endswith('/NbtAndroidAuto.xml'):
            text = entry['data'].decode('utf-8', 'replace')
            found = re.search(r'<pluginApp applicationType="(\w+)"[^>]*\btext="([^"]+)"', text)
            if found:
                menu = {'OnlineServices': 'ConnectedDrive'}.get(found.group(1), found.group(1))
                return '%s -> %s' % (menu, found.group(2))
    return 'ConnectedDrive -> CarPlay / Android Auto'


def uninstall(nbt, log, root=''):
    """Removes the two folders. Returns the gateway address that was stored there ('' if none), for a restart."""
    preflight_root = root + '/var/opt/hmi/data/rw'
    if nbt.run("test -d '%s'" % preflight_root, check=False)[0] != 0:
        raise InstallError('HMI data directory not found.')
    gateway = stored_gateway(nbt, root)
    nbt.run("test -d '%s' && touch '%s/disabled'" % (root + RT_DIR, root + RT_DIR), check=False)
    if not root:
        log('  stopping the Android Auto service')
        nbt.run('slay -f -Q -s TERM native_service', check=False)
        nbt.run('slay -f -Q -s TERM nbt_cluster', check=False)     # hides its cluster graphics on exit
        time.sleep(3)
        # iPod-over-Bluetooth helpers (iap.sh ends them itself when the service is gone; this is the safety net)
        for name in ('nbt_aa_ipod', 'nbt_ipod_tap', 'nbt_a2i_play'):
            nbt.run('slay -f -Q -s KILL %s' % name, check=False)
    for directory in (PLUGIN_DIR, RT_DIR):
        nbt.run("rm -r '%s'" % (root + directory), check=False)
        still = nbt.run("test -e '%s'" % (root + directory), check=False)[0] == 0
        log('  %s %s' % ('NOT removed' if still else 'removed', directory))
        if still:
            raise InstallError('Could not remove ' + directory)
    log(tr('done_uninstall'))
    return gateway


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
    # nbt_carplay's own lines (src/carplay): airplay: iPhone "<name>" (...);  Wi-Fi "<network name>", channel ...;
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
    sources = []
    for directory in (root + RT_DIR + '/logs', root + RT_DIR + '/logs.prev', root + RT_DIR + '/snapshots'):
        code, out, _ = nbt.run("ls '%s'" % directory, check=False)
        if code == 0:
            sources += [directory + '/' + name for name in out.decode('utf-8', 'replace').split()]
    sources += ['/fs/ram3/nbt-aa-plugin.log', '/fs/ram3/nbt-aa-boot.log', '/fs/ram3/nbt-aa-state', '/fs/ram3/nbt-cluster.log',
                '/fs/ram3/nbt-aa-native/iap.log', '/fs/ram3/nbt-aa-native/btipod.log',
                '/fs/ram3/nbt-aa-native/sound.log', root + RT_DIR + '/iap.off',
                '/fs/ram3/nbt-aa-native/native.log', '/fs/ram3/nbt-aa-native/native.log.1',
                '/fs/ram3/nbt-aa-native/native.log.head', '/fs/ram3/nbt-a2i-shim.log', '/fs/ram3/nbt-cp-bt-mode',
                '/fs/ram3/nbt-aa-native/decoder.notes', '/fs/ram3/nbt-reboot.log', root + RT_DIR + '/gateway',
                root + RT_DIR + '/VERSION', root + RT_DIR + '/vid.dpi',
                root + RT_DIR + '/sessions.log', root + RT_DIR + '/sessions.log.1',
                root + RT_DIR + '/boot.guard', root + RT_DIR + '/boot.guard.log',
                root + RT_DIR + '/boot.history', root + RT_DIR + '/alive']
    count = 0
    journal = {}   # sessions.log.1 and sessions.log as read, for summary.txt
    changed = []   # (name in the zip, {rule: places}) or (name, None) for a file left as it is
    with zipfile.ZipFile(target_zip, 'w', zipfile.ZIP_DEFLATED) as archive:
        def add(name, data):
            if isinstance(data, str):
                data = data.encode('utf-8', 'replace')
            data, counts = scrub(data)
            if counts is None or counts:
                changed.append((name, counts))
            archive.writestr(name, data)

        add('versions.txt', versions(nbt, log, root))
        add('idrive-files.txt', idrive_files(nbt, log, root))
        for path in sources:
            code, data, _ = nbt.run("cat '%s'" % path, check=False)
            if code == 0:
                add(path.lstrip('/'), data)
                count += 1
                if path.rsplit('/', 1)[1] in ('sessions.log', 'sessions.log.1'):
                    journal[path.rsplit('/', 1)[1]] = data.decode('utf-8', 'replace')
        _, data, _ = nbt.run('uname -a; ls -l %s %s; pidin 2>&1 | grep -e native_service -e nbt_ -e NmeCmdLine'
                             % (root + RT_DIR, root + PLUGIN_DIR), check=False)
        add('overview.txt', data)
        if journal:
            # both parts once more in one command: read one after the other (above), the journal could be moved to
            # its .1 in between, and the same lines would be counted twice
            both = "cat '%s/sessions.log.1' '%s/sessions.log' 2>/dev/null; true" % (root + RT_DIR, root + RT_DIR)
            _, data, _ = nbt.run(both, check=False)
            add('summary.txt', sessions_summary(data.decode('utf-8', 'replace')))
        lines = ['What was changed in the files of this zip before they were saved (on the PC; the head unit keeps',
                 'its files as they are). A filter of shapes: please look through the files before posting them.', '']
        places = 0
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
    if args.cli == 'credits':
        print(credits_text())
        return
    if args.cli == 'restart':
        def stored():   # only when the gateway is neither given nor found: ask the head unit, which needs the login
            if paramiko is None:
                return ''
            secret = None if args.key else getpass.getpass('%s %s@%s: ' % (tr('password'), args.user, args.host))
            nbt = Nbt(args.host, args.port, args.user, password=secret, key_file=args.key)
            try:
                return stored_gateway(nbt)
            finally:
                nbt.close()
        restart(args.host, print, checked_gateway(args.gateway), stored)
        return
    if paramiko is None:
        sys.exit(tr('no_paramiko'))
    cli_consent(args)
    password = None if args.key else getpass.getpass('%s %s@%s: ' % (tr('password'), args.user, args.host))
    if args.cli in ('watch', 'rescue'):   # these log in again and again, also while the head unit restarts
        def connect():
            return Nbt(args.host, args.port, args.user, password=password, key_file=args.key, log=lambda _: None,
                       quick=True)
        good = watch(connect, print) if args.cli == 'watch' else rescue(connect, print, args.root)
        sys.exit(0 if good else 1)
    nbt = Nbt(args.host, args.port, args.user, password=password, key_file=args.key)
    try:
        if args.cli == 'logs':
            save_logs(nbt, print, args.output or 'nbt-aa-logs-%s.zip' % time.strftime('%Y%m%d-%H%M%S'),
                      args.root)
        elif args.cli == 'install':
            install(nbt, print, args.root, checked_gateway(args.gateway), args.menu_only)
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
    # the car's gateway for the page's "Restart NBT": empty = the installer searches while installing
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
            if item.startswith('\0askrestart '):
                if messagebox.askyesno(APP_NAME, tr(item.split(' ', 1)[1])):
                    start('restart')
                continue
            output.configure(state='normal')
            output.insert('end', item + '\n')
            output.see('end')
            output.configure(state='disabled')
        root.after(100, pump)

    def start(action, extra=None):
        if paramiko is None and action != 'restart':
            messagebox.showerror(tr('error'), tr('no_paramiko'))
            return
        try:
            port = int(fields['port'].get())
        except ValueError:
            messagebox.showerror(tr('error'), 'Port?')
            return
        host, user, password = fields['host'].get().strip(), fields['user'].get().strip(), fields['password'].get()
        try:   # watch and rescue do not use the gateway: a wrong entry there must not stop them
            gateway = '' if action in ('watch', 'rescue') else checked_gateway(fields['gateway'].get())
        except InstallError as exc:
            messagebox.showerror(tr('error'), str(exc))
            return
        steps = bool(menu_only.get())   # read here, in the window's own thread
        for widget in widgets:
            widget.configure(state='disabled')
        log('--- ' + time.strftime('%H:%M:%S') + ' ' + tr('busy'))

        def stored():   # "Restart NBT" with no gateway given or found: the address kept on the head unit
            if paramiko is None or not (password or args.key):
                return ''
            try:
                connection = Nbt(host, port, user, password=password or None, key_file=args.key, log=log)
            except InstallError:
                return ''
            try:
                return stored_gateway(connection)
            finally:
                connection.close()

        def work():
            nbt = None
            ask = ''
            try:
                if action == 'restart':   # straight to the gateway: no login, nothing installed needed
                    restart(host, log, gateway, stored)
                    return
                if action in ('watch', 'rescue'):   # these log in again and again, also while the head unit restarts
                    def connect():
                        return Nbt(host, port, user, password=password or None, key_file=args.key,
                                   log=lambda _: None, quick=True)
                    if action == 'watch':
                        watch(connect, log)
                    else:
                        rescue(connect, log, args.root)
                    return
                nbt = Nbt(host, port, user, password=password or None, key_file=args.key, log=log)
                if action == 'logs':
                    save_logs(nbt, log, extra, args.root)
                elif action == 'install':
                    install(nbt, log, args.root, gateway, steps)
                    ask = '' if args.root else 'ask_restart'
                else:
                    kept = uninstall(nbt, log, args.root)
                    if kept and not gateway:
                        messages.put('\0gateway ' + kept)   # the folder with it is gone: keep it in the field
                    ask = '' if args.root else 'ask_restart_removed'
            except InstallError as exc:
                log('%s: %s' % (tr('error'), exc))
            except Exception as exc:  # unexpected: show it instead of dying silently
                log('%s: %s: %s' % (tr('error'), type(exc).__name__, exc))
            finally:
                if nbt:
                    nbt.close()
                messages.put('\0done')
                if ask:
                    messages.put('\0askrestart ' + ask)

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

    def do_restart():
        if messagebox.askyesno(APP_NAME, tr('confirm_restart')):
            start('restart')

    def do_rescue():
        if messagebox.askyesno(APP_NAME, tr('confirm_rescue')):
            start('rescue')

    def do_logs():
        target = filedialog.asksaveasfilename(defaultextension='.zip',
                                              initialfile='nbt-aa-logs-%s.zip' % time.strftime('%Y%m%d-%H%M%S'))
        if target:
            start('logs', target)

    for column, (key, command) in enumerate([('install', lambda: start('install')), ('uninstall', do_uninstall),
                                             ('restart', do_restart), ('logs', do_logs), ('credits', lambda: log(credits_text()))]):
        button = ttk.Button(buttons, text=tr(key), command=command)
        button.grid(row=0, column=column, padx=(0, 8))
        widgets.append(button)
    # second row: the installation in steps and what belongs to it
    menu_only = tk.BooleanVar(value=False)
    safety = ttk.Frame(buttons)
    safety.grid(row=1, column=0, columnspan=5, sticky='w', pady=(8, 0))
    tick = ttk.Checkbutton(safety, text=tr('menu_only'), variable=menu_only)
    tick.grid(row=0, column=0, padx=(0, 12))
    widgets.append(tick)
    for column, (key, command) in enumerate([('watch', lambda: start('watch')), ('rescue', do_rescue)], start=1):
        button = ttk.Button(safety, text=tr(key), command=command)
        button.grid(row=0, column=column, padx=(0, 8))
        widgets.append(button)
    log(tr('consent_given'))
    try:
        manifest = json.loads((payload_dir() / 'manifest.json').read_text(encoding='utf-8'))
        log('Package: %s (%d files)' % (manifest.get('version', '?'), len(manifest['files'])))
    except Exception as exc:
        log('%s: payload: %s' % (tr('error'), exc))
    log(CREDITS)
    if paramiko is None:
        log(tr('no_paramiko'))
    pump()
    root.mainloop()


def main():
    parser = argparse.ArgumentParser(description=APP_NAME)
    parser.add_argument('--cli', choices=['install', 'uninstall', 'logs', 'restart', 'credits', 'watch', 'rescue'],
                        help='run without a window; watch: after a restart, does the head unit stay up for 3 minutes; '
                             'rescue: switch the package off on a head unit that restarts again and again')
    parser.add_argument('--menu-only', action='store_true',
                        help='install: the first step of an installation in steps (menu entry only, service off)')
    parser.add_argument('--host', default=DEFAULT_HOST)
    parser.add_argument('--port', type=int, default=22)
    parser.add_argument('--user', default='root')
    parser.add_argument('--output', help='logs: target zip file')
    parser.add_argument('--gateway', default='', help='install, restart: IP address of the car\'s gateway for "Restart NBT" '
                                                      '(default: searched)')
    parser.add_argument('--accept-warnings', action='store_true',
                        help='install / uninstall: confirm the safety warnings and the disclaimer (README.md) without '
                             'being asked')
    parser.add_argument('--payload', help=argparse.SUPPRESS)
    # development only: key login and installing below a test directory (e.g. in a QNX build VM)
    parser.add_argument('--key', help=argparse.SUPPRESS)
    parser.add_argument('--root', default='', help=argparse.SUPPRESS)
    args = parser.parse_args()
    global PAYLOAD_OVERRIDE
    PAYLOAD_OVERRIDE = args.payload
    if args.cli:
        try:
            run_cli(args)
        except InstallError as exc:
            sys.exit('%s: %s' % (tr('error'), exc))
    else:
        run_gui(args)


if __name__ == '__main__':
    main()
