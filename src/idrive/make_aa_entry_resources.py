"""Build the local NbtAndroidAuto plugin package (XML, manifest, text/image zips). Never installs anything.
Usage: python make_aa_entry_resources.py <output-dir>   (libNbtAndroidAuto.so is built separately in the QNX VM)
Text ids 2..9 are the status lines (50..56: the settings pages; checkbox texts are in the XML) the plugin switches between (aa_entry_plugin.cpp kTxt*)."""
from pathlib import Path
import shutil
import sys
import zipfile
import xml.etree.ElementTree as ET

source = Path(__file__).resolve().parent
output = Path(sys.argv[1]).resolve()
output.mkdir(parents=True, exist_ok=True)
for name in ('NbtAndroidAuto.xml', 'NbtAndroidAuto.manifest'):
    ET.parse(source / name)
    shutil.copyfile(source / name, output / name)
# keep every line short: the page shows about 25 characters per line (car 2026-11-08)
GERMAN = {
    1: 'CarPlay / Android Auto',
    2: 'Telefon per USB verbinden',
    3: 'Kein Telefon verbunden',
    4: 'Wird gestartet ...',
    5: 'Geraet verbunden',   # session running (back since 2026-12-04, user; a space 2026-11-30 to 12-04)
    6: 'Telefon neu anstecken',
    7: 'Geraet nicht unterstuetzt',
    8: 'Dienst laeuft nicht',
    9: 'Nur das Telefon anstecken',
    10: 'Bildmodus',
    11: 'Split screen',
    12: 'Full width',
    13: 'Tipp: 16:9 + Split-Screen',
    14: 'Breitbild: etwas weicher',
    15: 'Wechsel: Telefon abziehen',
    16: 'Split screen (aktiv)',
    17: 'Full width (aktiv)',
    18: 'Bildmodus gespeichert',
    19: 'Dienst neu starten',
    20: 'Dienst startet neu',
    21: 'System neu starten',
    22: 'Head Unit jetzt neu starten?',
    23: 'Jetzt neu starten',
    24: 'Startet neu ...',
    25: 'Erst 30 s nach dem Start',
    26: 'Neustart laeuft bereits',
    27: 'Seite erneut oeffnen',
    28: 'Gateway nicht erreichbar',
    29: 'Neustart abgelehnt',
    30: 'Keine Antwort vom Gateway',
    31: 'Start at boot: on',
    32: 'Start at boot: off',
    33: 'Setting saved',
    34: 'Start at boot',
    35: 'Show widget at startup: on',
    36: 'Show widget at startup: off',
    37: 'Show widget at startup',
    38: 'Decoder: Software',
    39: 'Decoder: Hardware',
    40: 'Decoder',
    41: 'Widget size: Full width',
    42: 'Widget size: Small',
    43: 'Widget size: Trip only',
    44: 'Widget size: Car only',
    45: 'Widget size',
    46: 'Bitte System neu starten',
    50: 'Einstellungen',
    51: 'Erweitert',
    52: 'Zuruecksetzen',
    53: 'Alle Werte zuruecksetzen?',
    54: 'Ja',
    55: 'Nein',
    56: 'Neustart',
    57: 'CarPlay',
    58: 'Android Auto',
    59: 'Ton vom verbundenen Geraet abspielen',
    60: 'Ton von CarPlay abspielen',
    61: 'Ton von Android Auto abspielen',
    62: 'CarPlay Einstellungen',
    63: 'Android Auto Einstellungen',
    64: 'NAV oeffnet Navigation in CarPlay / Android Auto',
    65: 'NAV oeffnet die Navigation in CarPlay',
    66: 'NAV oeffnet die Navigation in Android Auto',
    67: 'OPTION druecken fuer',
    68: 'CarPlay Einstellungen.',
    69: 'Android Auto Einstellungen.',
    79: 'CarPlay / Android Auto Einstellungen.',
    # Advanced (2026-12-06): the note, the selection rows (by the choice), the TEL and voice rows (by the phone), the
    # selection pages' titles (aa_entry_plugin.cpp kChoices, kTxtTel*, kTxtVoice*)
    80: 'Optionen mit * gelten nach Neustart (unten)',
    81: 'Bei Verbindung oeffnen: Nie',
    82: 'Bei Verbindung oeffnen: Beim Start',
    83: 'Bei Verbindung oeffnen: Immer',
    84: 'Lautstaerke: -12 dB',
    85: 'Lautstaerke: -9 dB',
    86: 'Lautstaerke: -6 dB',
    87: 'Lautstaerke: -3 dB',
    88: 'Lautstaerke: 0 dB',
    89: 'Lautstaerke: +3 dB',
    90: 'Lautstaerke: +6 dB',
    91: 'Lautstaerke: +9 dB',
    92: 'Lautstaerke: +12 dB',
    93: 'Fahrerseite: Automatisch',
    94: 'Fahrerseite: Links',
    95: 'Fahrerseite: Rechts',
    96: 'Farbschema: Automatisch',
    97: 'Farbschema: Tag',
    98: 'Farbschema: Nacht',
    99: 'TEL oeffnet das Telefon in CarPlay / Android Auto',
    100: 'TEL oeffnet das Telefon in CarPlay',
    101: 'TEL oeffnet das Telefon in Android Auto',
    102: 'Sprachtaste halten fuer Siri / Google Assistant',
    103: 'Sprachtaste halten fuer Siri',
    104: 'Sprachtaste halten fuer Google Assistant',
    105: 'Bei Verbindung oeffnen',
    106: 'Lautstaerke',
    107: 'Fahrerseite',
    108: 'Farbschema',
    # the main page, under the OPTION hint (user 2026-12-06): what a long BACK does there
    109: 'BACK halten: zurueck zum',
    110: 'vorherigen iDrive-Bildschirm.',
    # Advanced (2026-12-06): the row of the redirected buttons and its page's title
    111: 'Diese Tasten zu CarPlay / Android Auto umleiten',
    112: 'Tasten umleiten',
}
ENGLISH = {
    1: 'CarPlay / Android Auto',
    2: 'Connect phone via USB',
    3: 'No phone connected',
    4: 'Starting ...',
    5: 'Device connected',   # session running (back since 2026-12-04, user)
    6: 'Reconnect the phone',
    7: 'Unsupported device',
    8: 'Service not running',
    9: 'Connect only the phone',
    10: 'Picture mode',
    11: 'Split screen',
    12: 'Full width',
    13: 'Tip: 16:9 + split screen',
    14: 'Widescreen: a bit softer',
    15: 'To switch: unplug phone',
    16: 'Split screen (active)',
    17: 'Full width (active)',
    18: 'Picture mode saved',
    19: 'Restart service',
    20: 'Service restarting',
    21: 'Restart system',
    22: 'Reboot head unit now?',
    23: 'Restart now',
    24: 'Rebooting ...',
    25: 'Not yet: 30 s after boot',
    26: 'Restart already running',
    27: 'Open the page again',
    28: 'Gateway not reachable',
    29: 'Reset refused by the unit',
    30: 'No answer from gateway',
    31: 'Start at boot: on',
    32: 'Start at boot: off',
    33: 'Setting saved',
    34: 'Start at boot',
    35: 'Show widget at startup: on',
    36: 'Show widget at startup: off',
    37: 'Show widget at startup',
    38: 'Decoder: Software',
    39: 'Decoder: Hardware',
    40: 'Decoder',
    41: 'Widget size: Full width',
    42: 'Widget size: Small',
    43: 'Widget size: Trip only',
    44: 'Widget size: Car only',
    45: 'Widget size',
    46: 'Please restart the system',
    50: 'Settings',
    51: 'Advanced',
    52: 'Reset',
    53: 'Reset all values?',
    54: 'Yes',
    55: 'No',
    56: 'Reboot',
    57: 'CarPlay',
    58: 'Android Auto',
    59: 'Play audio from the connected device',
    60: 'Play audio from CarPlay',
    61: 'Play audio from Android Auto',
    62: 'CarPlay Settings',
    63: 'Android Auto Settings',
    64: 'Open navigation in CarPlay / Android Auto with NAV',
    65: 'Open navigation in CarPlay when pressing NAV',
    66: 'Open navigation in Android Auto when pressing NAV',
    67: 'Press OPTION for',
    68: 'CarPlay Settings.',
    69: 'Android Auto Settings.',
    79: 'CarPlay / Android Auto Settings.',
    # Advanced (2026-12-06): see the German texts above
    80: 'Options marked * apply after a reboot (last entry)',
    81: 'Open when connected: Never',
    82: 'Open when connected: At startup',
    83: 'Open when connected: Always',
    84: 'Audio level: -12 dB',
    85: 'Audio level: -9 dB',
    86: 'Audio level: -6 dB',
    87: 'Audio level: -3 dB',
    88: 'Audio level: 0 dB',
    89: 'Audio level: +3 dB',
    90: 'Audio level: +6 dB',
    91: 'Audio level: +9 dB',
    92: 'Audio level: +12 dB',
    93: 'Driver side: Automatic',
    94: 'Driver side: Left',
    95: 'Driver side: Right',
    96: 'Color scheme: Automatic',
    97: 'Color scheme: Day',
    98: 'Color scheme: Night',
    99: 'Open telephone in CarPlay / Android Auto with TEL',
    100: 'Open telephone in CarPlay when pressing TEL',
    101: 'Open telephone in Android Auto when pressing TEL',
    102: 'Hold voice button for Siri / Google Assistant',
    103: 'Hold voice button for Siri',
    104: 'Hold voice button for Google Assistant',
    105: 'Open when connected',
    106: 'Audio level',
    107: 'Driver side',
    108: 'Color scheme',
    109: 'Hold BACK to go to',
    110: 'previous screen in iDrive.',
    111: 'Redirect these buttons to CarPlay / Android Auto',
    112: 'Redirect buttons',
}
# The redirected buttons' row in Advanced (user 2026-12-06): 113 + kind * 8 + mask, kind 0 no phone, 1 Android Auto,
# 2 CarPlay; mask 1 MEDIA, 2 TEL, 4 NAV (aa_entry_plugin.cpp kTxtRedirectFirst); its page's grey question 137 + kind
REDIRECT_FIRST, REDIRECT_QUESTION = 113, 137
for texts, phones, none, row, question in (
        (ENGLISH, ('CarPlay / Android Auto', 'Android Auto', 'CarPlay'), 'None', 'Buttons redirected to %s: %s',
         'Buttons redirected to %s'),
        (GERMAN, ('CarPlay / Android Auto', 'Android Auto', 'CarPlay'), 'Keine', 'Zu %s umgeleitet: %s',
         'Zu %s umgeleitete Tasten')):
    for kind, phone in enumerate(phones):
        texts[REDIRECT_QUESTION + kind] = question % phone
        for mask in range(8):
            keys = [name for bit, name in ((1, 'MEDIA'), (2, 'TEL'), (4, 'NAV')) if mask & bit]
            texts[REDIRECT_FIRST + kind * 8 + mask] = row % (phone, ', '.join(keys) if keys else none)
# The status lines once more for the full-screen page (state 13, iDrive's TerminalUI type; user 2026-12-04): there an
# element of iDrive's covers the line's start, so these copies start with HOLD_PAD spaces. Ids HOLD_FIRST.. in the
# order of HOLD_STATUS; the plugin maps them the same way (aa_entry_plugin.cpp, kHoldPadFirst).
HOLD_PAD = 30   # 20 until 2026-12-04 (car: "Device connected" lost its "Devi")
HOLD_FIRST = 70
HOLD_STATUS = (2, 3, 4, 5, 6, 7, 8, 9, 46)
for texts in (GERMAN, ENGLISH):
    for i, base in enumerate(HOLD_STATUS):
        texts[HOLD_FIRST + i] = ' ' * HOLD_PAD + texts[base].strip() if texts[base].strip() else texts[base]
    # the two lines under the status, where the settings are (user 2026-12-04; aa_entry_plugin.cpp kTxtHint*): "Press
    # OPTION for" (67), then "CarPlay Settings." / Android Auto / both (68 / 69 / 79, by the phone); under them what a
    # long BACK does (109 / 110, user 2026-12-06); padded alike
    for i in (67, 68, 69, 79, 109, 110):
        texts[i] = ' ' * HOLD_PAD + texts[i]
languages = ['de', 'en-UK', 'en-US', 'es-US', 'es-ES', 'fr-FR', 'fr-CA', 'it', 'pt', 'ru']
with zipfile.ZipFile(output / 'NbtAndroidAuto_ALL_Texts.zip', 'w', zipfile.ZIP_DEFLATED) as archive:
    for language in languages:
        texts = GERMAN if language == 'de' else ENGLISH
        body = '100000=' + language + '\n' + ''.join('%d=%s\n' % (k, v) for k, v in sorted(texts.items()))
        archive.writestr(language + '.txt', body)
with zipfile.ZipFile(output / 'NbtAndroidAuto_ALL_Images.zip', 'w'):
    pass
print('Local package resources created:', output)
