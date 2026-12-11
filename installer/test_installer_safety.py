#!/usr/bin/env python3
"""Test of what "Save logs" does on the PC, without a head unit:  python installer/test_installer_safety.py

The privacy filter (scrub, privacy.txt) and the session journal's summary (summary.txt). save_logs() runs for real: its
shell commands are executed by a POSIX sh below a folder that stands for the head unit (the installer's own --root
mechanism), with stand-ins for uname and pidin.

It proves the installer's logic; it does not prove anything about the head unit.
Needs a POSIX sh on the PATH (Linux, macOS, Git Bash); paramiko is not needed.
The tests of the install in steps, the emergency switch-off, "Watch after restart" and the connection's retries went
with those functions when the installer moved to the slots (2026-12-09).
"""
import hashlib
import json
import os
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path
from types import SimpleNamespace
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parent))
import nbt_aa_installer as inst  # noqa: E402

inst.GERMAN = False
SH = shutil.which('sh') or r'C:\Program Files\Git\usr\bin\sh.exe'
bad = 0


def check(what, condition):
    global bad
    print(('ok    ' if condition else 'WRONG ') + what)
    if not condition:
        bad = 1


class LocalNbt:
    """The installer's Nbt, with the commands run by a local sh instead of over SSH."""
    def __init__(self, world):
        self.world = world
        self.env = dict(os.environ, PATH=world.posix(world.bin) + os.pathsep + os.environ.get('PATH', ''))
        self.commands = []

    def run(self, command, stdin=b'', timeout=120, check=True):
        self.world.before_command(command)
        self.commands.append(command)
        if self.world.watch_command:
            self.world.watch_command(command)
        if self.world.writes_fail and ('touch ' in command or 'mv ' in command):
            return 1, b'', b'touch: Read-only file system\n'
        done = subprocess.run([SH, '-c', command], input=stdin, capture_output=True, env=self.env, timeout=60)
        if self.world.after:
            hook, self.world.after = self.world.after, None
            hook()
        if check and done.returncode != 0:
            raise inst.InstallError('Command failed (%d): %s\n%s' % (done.returncode, command,
                                                                    done.stderr.decode('utf-8', 'replace')))
        return done.returncode, done.stdout, done.stderr

    put = inst.Nbt.put

    def close(self):
        pass


def test_privacy(base):
    """scrub() on lines shaped like the real ones (the values are made up), and save_logs() end to end."""
    print('--- privacy filter of the saved zip')
    setup = (b'   47.957 airplay: SETUP {osName: "iPhone OS", sessionUUID: "7117621B-E55C-4D4D-8B1D-99DD043DE786", '
             b'name: "Some Phone", model: "iPhone14,5", deviceID: "A1:B2:C3:D4:E5:F6", macAddress: "a1:b2:c3:d4:e5:f7"}\n')
    out, counts = inst.scrub(setup)
    check('the phone name goes, osName, model and the session number stay',
          b'Some Phone' not in out and b'name: "<removed>"' in out and b'osName: "iPhone OS"' in out
          and b'model: "iPhone14,5"' in out and b'7117621B-E55C-4D4D-8B1D-99DD043DE786' in out)
    check('of an address the first three bytes stay',
          b'deviceID: "A1:B2:C3:xx:xx:xx"' in out and b'macAddress: "a1:b2:c3:xx:xx:xx"' in out and b'D4:E5:F6' not in out
          and counts == {'phone name': 1, 'device address (last three bytes)': 2})
    keep = (b'Jan 01 00:14:17    2 20001     0 io-fs-media: IPOD:ACP-I2C - ipod_i2c_lock with enum = 1\n'
            b'10:55:01 state=running phone=1 session=3 reboot=0 kind=carplay reverse=0 hidden=0\n'
            b'  857.932 usb: device 05ac:12a8 on bus 0 device 3, 4 configurations\n'
            b'      cert (20 bytes):\n        00 11 22 33 44 55 66 77 88 99 aa bb cc dd ee ff 00 11 22 33\n'
            b'sha1 AA:BB:CC:DD:EE:FF:00:11:22:33:44:55:66:77:88:99:AA:BB:CC:DD\n'
            b'3025422163 39392 /opt/hmi/lib/libAppFramework.A.so\n'
            b'summary: result=PAIR_REFUSED phase=pair ran_ms=5210 usb_ms=310 frames=0\n')
    out, counts = inst.scrub(keep)
    check('times, USB numbers, a hex dump, a 20 byte fingerprint, sums and a summary line are left alone',
          out == keep and counts == {})
    out, counts = inst.scrub(b'BT-Service: connect to 00-1A-7D-DA-71-13 ok\nvin WBA5A5C50FD123456 seen\n'
                             b'SerialNumber: F2LXK0ABCD12 udid=00008101-000A1234 serial "X1"\n'
                             b'call from +48123456789, price +100, code +1234\n')
    check('an address with dashes, 17 characters shaped like a vehicle number, serial numbers, a telephone number',
          b'00-1A-7D:xx:xx:xx' in out and b'WBA5A5C50FD123456' not in out and b'F2LXK0ABCD12' not in out
          and b'00008101-000A1234' not in out and b'+48123456789' not in out and b'+100' in out and b'+1234' in out
          and counts == {'device address (last three bytes)': 1, '17 characters shaped like a vehicle number': 1,
                         'serial number': 2, 'telephone number': 1})
    binary = b'\x89PNG' + b'\x00' * 8 + b'A1:B2:C3:D4:E5:F6'
    check('a file with many zero bytes is not text: left as it is', inst.scrub(binary) == (binary, None))
    out, counts = inst.scrub(b'x' * 200 + b'\x00 phone A1:B2:C3:D4:E5:F6\n')
    check('a log with one stray zero byte is still filtered', b'D4:E5:F6' not in out and counts)
    own = (b'   12.100 airplay: iPhone "Some Phone" (iPhone14,5, 19.1)\n'
           b'   12.200 iap2: Wi-Fi "Home Net 5G", channel 36, security 2\n'
           b'   12.300 iap2: InitiateCall 0048123456789 (nbt_knob, the cluster\'s list)\n'
           b'   12.310 iap2: InitiateCall *100# (nbt_knob, the cluster\'s list)\n'
           b'   12.320 iap2: InitiateCall redial (nbt_knob, the cluster\'s list)\n'
           b'   12.400 pair: record from the state directory (HostID 7117621B-E55C-4D4D-8B1D-99DD043DE786)\n'
           b'   12.500 airplay: identity 11223344-5566-7788-99AA-BBCCDDEEFF00, key 0123456789abcdef...\n'
           b'   12.600 airplay: pair-verify done: iPhone 0A1B2C3D-0000-1111-2222-333344445555, control connection encrypted\n'
           b'   12.700 ncm: interface up, MAC 02:11:22:33:44:55, address fe80::11:22ff:fe33:4455\n'
           b'   12.800 iap2: CarPlayStartSession: [fe80::a1b2:c3ff:fed4:e5f6]:7000, a1:b2:c3:d4:e5:f6\n')
    out, counts = inst.scrub(own)
    check('nbt_carplay\'s own lines: phone name, Wi-Fi name, dialled numbers, pairing identifiers, link-local addresses',
          not any(part in out for part in (b'Some Phone', b'Home Net', b'0048123456789', b'*100#', b'7117621B',
                                           b'11223344-5566', b'0A1B2C3D', b'11:22ff', b'a1b2:c3ff', b'33:44:55',
                                           b'd4:e5:f6'))
          and b'InitiateCall redial (nbt_knob' in out and b'channel 36' in out and b'iPhone14,5' in out
          and b']:7000' in out and counts.get('dialled number') == 2 and counts.get('pairing identifier') == 3
          and counts.get('link-local network address') == 2)

    knob = (b'  857.100 [Cluster] recent calls (PHONE key), list 0A: Some Person | 0048123456789 | Other One; focus 1\n'
            b'  857.200 [Cluster] favourites (long push), list 0B: \xe2\x98\x85 Some Person; focus 1, marked\n'
            b'  857.300 [Cluster] push on "dial 0048123456789" (recent calls)\n'
            b'  857.310 [Cluster] to the iPhone: dial 0048123456789\n'
            b'  857.400 [Cluster] call (state), list 0C: Some Person | 0048123456789 | Hang up; focus 3\n'
            b'  857.500 [Cluster] track (roller), list 0D: <prev> | A Song | <next>; focus 2\n'
            b'  857.600 [Cluster] push on "hangup" (call)\n'
            b'  857.700 [Cluster] to the iPhone: redial\n')
    out, counts = inst.scrub(knob)
    check('knob.log: the rows of the telephone lists and dialled numbers go, the kind of list, the focus and other lists stay',
          b'Some Person' not in out and b'Other One' not in out and b'0048123456789' not in out
          and b'[Cluster] recent calls (PHONE key), list 0A: <removed>; focus 1' in out
          and b'list 0B: <removed>; focus 1, marked' in out and b'list 0C: <removed>; focus 3' in out
          and b'push on "dial <removed>" (recent calls)' in out and b'to the iPhone: dial <removed>' in out
          and b'list 0D: <prev> | A Song | <next>; focus 2' in out and b'push on "hangup" (call)' in out
          and b'to the iPhone: redial' in out)
    quoted = (b'   12.100 airplay: iPhone "Some "best" Phone" (iPhone14,5, 19.1)\n'
              b'   12.200 iap2: Wi-Fi "Home "5G" Net", channel 36, security 2\n'
              b'   47.957 airplay: SETUP {name: "Some "best" Phone", model: "iPhone14,5"}\n'
              b'   12.500 airplay: identity 11223344-5566-7788-99AA-BBCCDDEEFF00, key 0123456789abcdef...\n')
    out, counts = inst.scrub(quoted)
    check('a name with quotation marks in it goes whole, and the key that comes with the identity',
          b'best' not in out and b'5G' not in out and b'Some' not in out and b'Home' not in out
          and b'0123456789abcdef' not in out and b'(iPhone14,5, 19.1)' in out and b'channel 36' in out
          and b'model: "iPhone14,5"' in out)
    out, counts = inst.scrub(b'short\x00 A1:B2:C3:D4:E5:F6\n')
    check('a short log with one zero byte is still filtered', b'D4:E5:F6' not in out and counts)

    class Unit:
        """Answers save_logs()'s commands with made-up files."""
        files = {'/var/opt/hmi/data/rw/NbtAndroidAutoRT/logs/carplay-last.log': setup,
                 '/var/opt/hmi/data/rw/NbtAndroidAutoRT/sessions.log':
                     b'29.200 session 1 start kind=carplay bus=0 dev=2\n'
                     b'30.900 session 1 end kind=carplay session_ms=1700 exit=21 by=self result=PAIR_REFUSED phase=PAIR\n',
                 '/var/opt/hmi/data/rw/NbtAndroidAutoRT/logs/states.txt': b'10:55:01 state=running\n',
                 '/var/opt/hmi/data/rw/NbtAndroidAutoRT/logs/picture.bin': binary,
                 '/fs/ram3/nbt-aa-native/native.log': b'[native] phone A1:B2:C3:D4:E5:F6\n'}

        def run(self, command, stdin=b'', timeout=120, check=True):
            if command.startswith("ls '"):
                folder = command[4:-1]
                names = [name.rsplit('/', 1)[1] for name in self.files if name.rsplit('/', 1)[0] == folder]
                return (0, ' '.join(names).encode(), b'') if names else (1, b'', b'')
            if command.startswith("cat '") and "' '" in command:    # several files in one go, those that are there
                names = command[5:command.rindex("'")].split("' '")
                return 0, b''.join(self.files.get(name, b'') for name in names), b''
            if command.startswith("cat '"):
                data = self.files.get(command[5:-1])
                return (1, b'', b'') if data is None else (0, data, b'')
            if command.startswith('uname -a; ls -l'):
                return 0, b'-rw 1 root root 5 Dec 07 10:00 gateway\n  12 1 native_service 10 r RECEIVE\n', b''
            return 0, b'', b''

    log = []
    target = os.path.join(base, 'logs.zip')
    os.makedirs(base, exist_ok=True)
    inst.save_logs(Unit(), log.append, target)
    import zipfile
    with zipfile.ZipFile(target) as archive:
        names = archive.namelist()
        cp = archive.read('var/opt/hmi/data/rw/NbtAndroidAutoRT/logs/carplay-last.log')
        native = archive.read('fs/ram3/nbt-aa-native/native.log')
        picture = archive.read('var/opt/hmi/data/rw/NbtAndroidAutoRT/logs/picture.bin')
        states = archive.read('var/opt/hmi/data/rw/NbtAndroidAutoRT/logs/states.txt')
        privacy = archive.read('privacy.txt').decode()
        everything = b''.join(archive.read(name) for name in names if not name.endswith('picture.bin'))
    check('the saved zip: no file in it holds the name or a whole address',
          b'Some Phone' not in everything and b'D4:E5:F6' not in everything and b'd4:e5:f7' not in everything
          and b'name: "<removed>"' in cp and b'A1:B2:C3:xx:xx:xx' in native)
    check('the saved zip: a file that is not text and a file with nothing to remove are saved byte for byte',
          picture == binary and states == b'10:55:01 state=running\n')
    check('privacy.txt names each changed file with its counts, and the file left as it is',
          'carplay-last.log: device address (last three bytes) x2, phone name x1' in privacy
          and 'native.log: device address (last three bytes) x1' in privacy
          and 'picture.bin: not text, saved as it is' in privacy and 'states.txt' not in privacy)
    with zipfile.ZipFile(target) as archive:
        summary = archive.read('summary.txt').decode()
    check('the saved zip has summary.txt from the journal', '  1 x carplay PAIR_REFUSED in PAIR' in summary)
    check('the log says how many places were filtered and points to privacy.txt',
          any('4 places' in line and 'privacy.txt' in line for line in log))


def test_summary():
    print('--- summary of the session journal')
    journal = ('12.345 service start pid=1234\n'
               '29.200 session 1 start kind=carplay bus=0 dev=2\n'
               '857.900 session 1 end kind=carplay session_ms=828700 exit=0 by=self result=UNPLUGGED phase=VIDEO\n'
               '860.100 session 2 start kind=carplay bus=0 dev=3\n'
               '866.300 session 2 end kind=carplay session_ms=6200 exit=21 by=self result=PAIR_REFUSED phase=PAIR\n'
               '870.000 session 3 start kind=carplay bus=0 dev=4\n'
               '14.100 service start pid=900\n'
               '30.000 session 1 start kind=android_auto\n'
               '31.000 session 1 end kind=android_auto session_ms=1000 exit=1 by=self\n'
               'a line that is no journal line\n'
               '40.000 note (+3 lines not written)\n'
               '50.000 session 2 start kind=carplay bus=0 dev=2\n'
               '56.000 session 2 end kind=carplay session_ms=6000 exit=21 by=self result=PAIR_REFUSED phase=PAIR\n'
               '60.000 session 3 start kind=carplay bus=0 dev=2\n')
    text = inst.sessions_summary(journal)
    check('two starts of the service and six sessions are counted',
          'starts of the service: 2\n' in text and 'sessions: 6\n' in text)
    check('the ends are counted by kind, result and phase',
          '  2 x carplay PAIR_REFUSED in PAIR\n' in text and '  1 x carplay UNPLUGGED in VIDEO\n' in text)
    check('a session open when the service started again is CUT_OFF, the last open one is NO_END_LINE',
          '  1 x carplay CUT_OFF\n' in text and '  1 x carplay NO_END_LINE\n' in text
          and '  at 870.000 session 3 carplay: CUT_OFF' in text and '  at 60.000 session 3 carplay: NO_END_LINE' in text)
    check('an end line without a result (a program that prints no summary) is NO_SUMMARY',
          '  1 x android_auto NO_SUMMARY\n' in text
          and '  at 30.000 session 1 android_auto: NO_SUMMARY by=self exit=1 session_ms=1000' in text)
    text = inst.sessions_summary('857.900 session 9 end kind=carplay session_ms=5 exit=0 by=self result=UNPLUGGED phase=VIDEO\n')
    check('an end whose start line is gone (the journal was cut) still counts',
          'sessions: 1\n' in text and '  at ? session 9 carplay: UNPLUGGED' in text)
    check('an empty journal: no sessions, no error', 'sessions: 0\n' in inst.sessions_summary(''))
    # the journal at its limit (30 lines in 60 s, the "service start" line among them): a session that starts and
    # fails every 2 s; the service's start, 14 sessions with both lines and the start of the 15th are 30 lines, so
    # the end line of the 15th may just not have been written, and "cut off" cannot be said
    busy = '5.000 service start pid=1\n'
    for i in range(15):
        busy += '%d.000 session %d start kind=carplay bus=0 dev=2\n' % (10 + 2 * i, i + 1)
        if i < 14:
            busy += '%d.500 session %d end kind=carplay not started: nbt_decoder not ready\n' % (10 + 2 * i, i + 1)
    busy += '9.000 service start pid=2\n'
    text = inst.sessions_summary(busy)
    check('no end line with the journal at its limit: LINES_LEFT_OUT, not CUT_OFF',
          '  at 38.000 session 15 carplay: LINES_LEFT_OUT' in text and 'CUT_OFF\n' not in text)
    quiet = ('5.000 service start pid=1\n' + ''.join('%d.000 note %d\n' % (10 + i, i) for i in range(30))
             + '200.000 session 1 start kind=carplay bus=0 dev=2\n9.000 service start pid=2\n')
    check('the limit was reached long before the session: CUT_OFF as before',
          '  at 200.000 session 1 carplay: CUT_OFF' in inst.sessions_summary(quiet))


def main():
    base = tempfile.mkdtemp(prefix='nbt-installer-test-')
    try:
        test_summary()
        test_privacy(os.path.join(base, 'p'))
        test_install_clears_proof(Path(base) / 'install')
    finally:
        shutil.rmtree(base, ignore_errors=True)
    print('ALL OK' if not bad else 'FAILED')
    sys.exit(bad)


def test_install_clears_proof(base):
    root = base.as_posix()
    target = Path(root + inst.RT_DIR) / 'slot-a'
    other = target.with_name('slot-b')
    records = ('state', 'keyoff', 'retry', 'unproven', 'proven')
    for slot in (target, other):
        slot.mkdir(parents=True)
        for name in records:
            (slot / name).write_bytes(b'old\n')

    def before_command(command):
        if command == "cat > '%s/version.tmp'" % target.as_posix():
            check('install keeps the proof marker under lock until the new version is written',
                  (target / 'installing').exists() and (target / 'proven').exists())
        if command == "rm -f '%s/installing'" % target.as_posix():
            check('install clears the slot records before releasing its lock',
                  (target / 'installing').exists() and all(not (target / name).exists() for name in records))

    world = SimpleNamespace(bin=base, posix=lambda path: path.as_posix(), before_command=before_command,
                            watch_command=None, writes_fail=False, after=None)
    nbt = LocalNbt(world)
    nbt.dry_run = False
    manifest = {'layout': 'slots', 'version': 'test', 'files': []}
    with patch.object(inst, 'load_manifest', return_value=manifest), patch.object(inst, 'preflight'):
        inst.install(nbt, lambda _: None, root=root, slot='a')
    check('install selects a fresh slot and preserves fallback proof',
          Path(root + inst.SLOT_FILE).read_bytes() == b'a\n'
          and all(not (target / name).exists() for name in (*records, 'installing'))
          and all((other / name).read_bytes() == b'old\n' for name in records))


if __name__ == '__main__':
    main()
