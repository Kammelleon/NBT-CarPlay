#!/usr/bin/env python3
"""Test of the installer's safety functions on a PC, without a head unit:  python installer/test_installer_safety.py

install(menu_only), rescue() and the files they leave run for real: their shell commands are executed by a POSIX sh
below a folder that stands for the head unit (the installer's own --root mechanism), with stand-ins for uname, sloginfo,
pidin and slay. watch() and the retry logic of rescue() run against scripted connections and a clock that only moves
when the code waits. idrive_files() is fed the text cksum prints.

It proves the installer's logic. It does not prove anything about the head unit: how soon after a start it accepts a
login, what iDrive does without the manifest, or whether a write reaches the flash before a reset.
Needs a POSIX sh on the PATH (Linux, macOS, Git Bash); paramiko is not needed.
"""
import hashlib
import json
import os
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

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


class Clock:
    """Time that only moves when the code under test waits."""
    def __init__(self):
        self.now = 0.0

    def clock(self):
        return self.now

    def pause(self, seconds):
        self.now += seconds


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


class World:
    """A folder that stands for the head unit, a package to install into it, and what its connection does."""
    def __init__(self, base):
        self.base = Path(base)
        self.root = self.base / 'unit'
        self.bin = self.base / 'bin'
        self.payload = self.base / 'payload'
        for directory in (self.root / 'var/opt/hmi/data/rw', self.root / 'opt/mm/bin', self.root / 'opt/mm/lib/cinemo',
                          self.root / 'opt/hmi/data/ro', self.bin, self.payload):
            directory.mkdir(parents=True)
        (self.root / 'opt/mm/lib/cinemo/cinemo_classes.xml').write_text('<x/>')
        (self.root / 'opt/hmi/data/ro/version.txt').write_text('test build\n')
        self.script(self.root / 'opt/mm/bin/NmeCmdLine', 'exit 0')
        self.script(self.bin / 'uname', 'case "$1" in -s) echo QNX;; -m) echo x86pc;; -r) echo 6.5.0;; *) echo QNX test;; esac')
        self.script(self.bin / 'sloginfo', 'echo "Jan 01 00:00:01 5 10000 0 Application Version: NBT_TEST_1"')
        self.script(self.bin / 'pidin', 'echo "     pid Arguments"; echo "  155697 /opt/hmi/bin/zipped/HmiMain3D -c -ro"')
        self.script(self.bin / 'slay', 'echo "$*" >> "%s"; exit 0' % self.posix(self.base / 'slayed'))
        files = []
        for name, target in (('NbtAndroidAuto.manifest', inst.PLUGIN_DIR + '/NbtAndroidAuto.manifest'),
                             ('boot.sh', inst.RT_DIR + '/boot.sh'), ('native_service', inst.RT_DIR + '/native_service'),
                             ('NbtAndroidAuto.xml', inst.PLUGIN_DIR + '/NbtAndroidAuto.xml'),
                             ('libNbtAndroidAuto.so', inst.PLUGIN_DIR + '/libNbtAndroidAuto.so')):
            data = ('content of %s\n' % name).encode()
            (self.payload / name).write_bytes(data)
            files.append({'source': name, 'target': target, 'mode': '644', 'sha256': hashlib.sha256(data).hexdigest()})
        (self.payload / 'manifest.json').write_text(json.dumps({'version': 'test', 'files': files}))
        inst.PAYLOAD_OVERRIDE = str(self.payload)
        self.rt = self.root / inst.RT_DIR.lstrip('/')
        self.plugin = self.root / inst.PLUGIN_DIR.lstrip('/')
        self.plan = []          # per connection attempt: 'no', 'login', or the number of commands it lasts (None: all)
        self.left = None
        self.attempts = 0
        self.on_reset = None    # called when a connection breaks: what the reset does to the files
        self.watch_command = None   # called with every command
        self.after = None           # called once, after the command that is running
        self.writes_fail = False    # the head unit's folder cannot be written
        self.nbt = LocalNbt(self)

    @staticmethod
    def posix(path):
        return str(path).replace('\\', '/')

    def script(self, path, body):
        path.write_bytes(('#!/bin/sh\n' + body + '\n').encode())
        path.chmod(0o755)

    def connect(self):
        self.attempts += 1
        step = self.plan.pop(0) if self.plan else None
        if step == 'no':
            raise inst.InstallError('No connection')
        if step == 'login':
            raise inst.LoginError('Login failed')
        self.left = step
        return self.nbt

    def before_command(self, command):
        if self.left is not None:
            if self.left == 0:
                self.left = None
                if self.on_reset:
                    self.on_reset()
                raise OSError('connection reset')
            self.left -= 1

    def switched_off(self):
        return ((self.rt / 'disabled').exists() and not (self.plugin / 'NbtAndroidAuto.manifest').exists()
                and (self.rt / 'manifest.off').exists())


def test_install_in_steps(base):
    print('--- installation in steps')
    world = World(base)
    root = world.posix(world.root)
    log = []
    inst.install(world.nbt, log.append, root, menu_only=True)
    check('step 1: every file of the package is on the head unit',
          all((world.root / f.lstrip('/')).exists() for f in (inst.RT_DIR + '/boot.sh', inst.RT_DIR + '/native_service',
                                                              inst.PLUGIN_DIR + '/NbtAndroidAuto.xml',
                                                              inst.PLUGIN_DIR + '/libNbtAndroidAuto.so',
                                                              inst.PLUGIN_DIR + '/NbtAndroidAuto.manifest')))
    check('step 1: the service is off (the file "disabled" is there)', (world.rt / 'disabled').exists())
    writes = [c for c in world.nbt.commands if c.startswith('cat > ')]
    touched = [i for i, c in enumerate(world.nbt.commands) if c.startswith('touch ') and c.endswith("/disabled'")]
    check('step 1: "disabled" was written before the first file of the package',
          bool(touched) and touched[0] < world.nbt.commands.index(writes[0]))
    check('step 1: the manifest was written last', 'NbtAndroidAuto.manifest' in writes[-1])
    check('step 1: the log says what to do next', any('Step 1 done' in line for line in log))
    check('step 1: the log names the iDrive files', any(line.startswith('iDrive files:') for line in log))
    (world.rt / 'boot.guard').write_text('0 2\n')
    (world.rt / 'manifest.off').write_text('left by the emergency switch\n')
    log = []
    inst.install(world.nbt, log.append, root)
    check('step 2 (a normal install): the service is on', not (world.rt / 'disabled').exists())
    check('step 2: the restart guard is reset and the log says it had switched the service off',
          not (world.rt / 'boot.guard').exists() and any('restart guard had switched' in line for line in log))
    check('step 2: the manifest set aside by the emergency switch is gone, the plugin has its own again',
          not (world.rt / 'manifest.off').exists() and (world.plugin / 'NbtAndroidAuto.manifest').exists())
    check('step 2: the log ends as before', any(line.startswith('Done.') for line in log))

    # a package of 2026.11.28 or older on the head unit: refused, and the first step must not leave "disabled" in it
    old = World(Path(base) / 'old')
    (old.rt).mkdir(parents=True)
    (old.rt / 'iap.sh').write_text('old package\n')
    try:
        inst.install(old.nbt, lambda _: None, old.posix(old.root), menu_only=True)
        check('an old package on the head unit: the first step is refused', False)
    except inst.InstallError as exc:
        check('an old package on the head unit: the first step is refused', 'Nothing was written' in str(exc))
    check('  and nothing was written into it: no "disabled", no file of the new package, not even the plugin folder',
          sorted(p.name for p in old.rt.iterdir()) == ['iap.sh'] and not old.plugin.exists())

    # a USB stick with NBTAAOFF is plugged in when the installation starts: refused before anything is written
    plugged = World(Path(base) / 'plugged')
    (plugged.root / 'mnt/umass0').mkdir(parents=True)
    (plugged.root / 'mnt/umass0/nbtaaoff.txt').write_text('')
    try:
        inst.install(plugged.nbt, lambda _: None, plugged.posix(plugged.root))
        check('the stick is plugged in at the start: the installation is refused', False)
    except inst.InstallError as exc:
        check('the stick is plugged in at the start: the installation is refused',
              'NBTAAOFF' in str(exc) and 'Nothing was written' in str(exc))
    check('  and nothing was written: no package folder, no plugin folder',
          not plugged.rt.exists() and not plugged.plugin.exists())

    # an update of an installed package; the stick comes while the files are written and the start script switches
    # off BEFORE the new manifest is there ("disabled" written, the old manifest set aside). The installer then
    # writes its manifest and removes "disabled": only the stick itself tells this from a switch-off of long ago.
    early = World(Path(base) / 'early')
    inst.install(early.nbt, lambda _: None, early.posix(early.root))
    seen = []

    def stick_early(command):
        if command.startswith('cat > ') and not seen:
            seen.append(1)
            (early.root / 'fs/usb0').mkdir(parents=True)
            (early.root / 'fs/usb0/NBTAAOFF').write_text('')
            (early.rt / 'disabled').write_text('')
            (early.plugin / 'NbtAndroidAuto.manifest').rename(early.rt / 'manifest.off')
    early.watch_command = stick_early
    said = []
    try:
        inst.install(early.nbt, said.append, early.posix(early.root))
        check('the switch-off came before the new manifest was written: no "Done"', False)
    except inst.InstallError as exc:
        check('the switch-off came before the new manifest was written: no "Done"',
              'NBTAAOFF' in str(exc) and bool(seen) and not any(line.startswith('Done.') for line in said))
    check('  and the package is off: "disabled" is there, the manifest is set aside, none in the plugin folder',
          (early.rt / 'disabled').exists() and (early.rt / 'manifest.off').exists()
          and not (early.plugin / 'NbtAndroidAuto.manifest').exists())
    (early.root / 'fs/usb0/NBTAAOFF').unlink()
    early.watch_command = None
    said = []
    inst.install(early.nbt, said.append, early.posix(early.root))
    check('the stick taken out, "Install / Update" again: the package is on',
          not (early.rt / 'disabled').exists() and (early.plugin / 'NbtAndroidAuto.manifest').exists()
          and not (early.rt / 'manifest.off').exists() and any(line.startswith('Done.') for line in said))

    # a USB stick with NBTAAOFF during the installation: the start script moves the manifest away again
    race = World(Path(base) / 'race')

    def stick(command):
        if 'NbtAndroidAuto.manifest.tmp' in command and command.startswith('chmod '):
            race.after = lambda: ((race.rt / 'disabled').write_text(''),
                                  (race.plugin / 'NbtAndroidAuto.manifest').rename(race.rt / 'manifest.off'))
    race.watch_command = stick
    try:
        inst.install(race.nbt, lambda _: None, race.posix(race.root))
        check('the manifest is moved away during the installation: the installer says so instead of "Done"', False)
    except inst.InstallError as exc:
        check('the manifest is moved away during the installation: the installer says so instead of "Done"',
              'NBTAAOFF' in str(exc))
    check('  and the manifest that was set aside is still there (not deleted)', (race.rt / 'manifest.off').exists())
    check('  and the package is off as the stick wants it: "disabled" is there, no manifest in the plugin folder',
          (race.rt / 'disabled').exists() and not (race.plugin / 'NbtAndroidAuto.manifest').exists())

    # the same switch-off a moment later: after the installer's first look at the manifest
    late = World(Path(base) / 'late')

    def stick_late(command):
        if 'boot.guard' in command and command.startswith('cat '):
            late.after = lambda: ((late.rt / 'disabled').write_text(''),
                                  (late.plugin / 'NbtAndroidAuto.manifest').rename(late.rt / 'manifest.off'))
    late.watch_command = stick_late
    said = []
    try:
        inst.install(late.nbt, said.append, late.posix(late.root))
        check('the switch-off comes after the first look: the installer still says so instead of "Done"', False)
    except inst.InstallError as exc:
        check('the switch-off comes after the first look: the installer still says so instead of "Done"',
              'NBTAAOFF' in str(exc) and not any(line.startswith('Done.') for line in said))
    check('  and the package is off: "disabled" is there, the manifest is set aside',
          (late.rt / 'disabled').exists() and (late.rt / 'manifest.off').exists()
          and not (late.plugin / 'NbtAndroidAuto.manifest').exists())

    # "disabled" written between the two steps of the switch (the manifest still in place at the first look)
    half = World(Path(base) / 'half')

    def stick_half(command):
        if command.startswith('rm -f ') and command.endswith("/disabled'"):
            half.after = lambda: (half.rt / 'disabled').write_text('')
    half.watch_command = stick_half
    try:
        inst.install(half.nbt, lambda _: None, half.posix(half.root))
        check('"disabled" comes back right after the installer removed it: no "Done"', False)
    except inst.InstallError as exc:
        check('"disabled" comes back right after the installer removed it: no "Done"', 'NBTAAOFF' in str(exc))
    check('  and the package is off: "disabled" stays, the manifest is set aside',
          (half.rt / 'disabled').exists() and (half.rt / 'manifest.off').exists()
          and not (half.plugin / 'NbtAndroidAuto.manifest').exists())


def test_rescue(base):
    print('--- emergency switch-off')
    world = World(base)
    root = world.posix(world.root)
    inst.install(world.nbt, lambda _: None, root)
    before = sorted(p.name for p in list(world.rt.iterdir()) + list(world.plugin.iterdir()))
    time = Clock()
    log = []
    good = inst.rescue(world.connect, log.append, root, pause=time.pause, clock=time.clock)
    check('a head unit that stays up: switched off with one login', good and world.attempts == 1 and world.switched_off())
    check('  after 5 s of waiting, not before', time.now == 5)
    after = sorted(p.name for p in list(world.rt.iterdir()) + list(world.plugin.iterdir()))
    check('  nothing was deleted: only "disabled" is new and the manifest moved',
          after == sorted([n for n in before if n != 'NbtAndroidAuto.manifest'] + ['disabled', 'manifest.off']))
    check('  the moved manifest is the package\'s own', (world.rt / 'manifest.off').read_text() == 'content of NbtAndroidAuto.manifest\n')
    check('  with --root nothing is stopped', not (world.base / 'slayed').exists())
    inst.install(world.nbt, lambda _: None, root)
    check('"Install / Update" switches everything on again',
          not (world.rt / 'disabled').exists() and (world.plugin / 'NbtAndroidAuto.manifest').exists()
          and not (world.rt / 'manifest.off').exists())

    # a head unit that restarts again and again: 5 logins fail, one lasts exactly as long as the switch-off command
    # and the reset then loses what was written, 3 more fail, then one lasts
    def lost_write():
        (world.rt / 'disabled').unlink()
        (world.rt / 'manifest.off').rename(world.plugin / 'NbtAndroidAuto.manifest')
    world.attempts = 0
    world.plan = ['no'] * 5 + [1] + ['no'] * 3 + [None]
    world.on_reset = lost_write
    time = Clock()
    log = []
    good = inst.rescue(world.connect, log.append, root, pause=time.pause, clock=time.clock)
    check('a head unit that keeps restarting: switched off at the 10th login attempt', good and world.attempts == 10)
    check('  the switch-off was written twice (the first one was lost by the reset)',
          sum('switch-off written' in line for line in log) == 2 and world.switched_off())
    world.on_reset = None

    # logins work, but nothing can be written: it must end after the limit and say why
    world.attempts = 0
    world.plan = []
    world.writes_fail = True
    (world.rt / 'disabled').unlink()
    (world.rt / 'manifest.off').rename(world.plugin / 'NbtAndroidAuto.manifest')
    time = Clock()
    log = []
    good = inst.rescue(world.connect, log.append, root, pause=time.pause, clock=time.clock)
    check('logins work but the folder cannot be written: gives up after 15 minutes instead of trying for ever',
          not good and 899 <= time.now <= 906)
    check('  and says that logins worked and what the head unit answered',
          any('logins worked' in line and 'Read-only file system' in line for line in log)
          and not any('SWITCHED OFF' in line for line in log))
    world.writes_fail = False

    bare = World(Path(base) / 'bare')    # a head unit without the package
    time = Clock()
    log = []
    good = inst.rescue(bare.connect, log.append, bare.posix(bare.root), pause=time.pause, clock=time.clock)
    check('a head unit without the package: says that there was no manifest to set aside',
          good and any('no manifest to set aside' in line for line in log))

    world2 = World(Path(base) / 'second')
    root2 = world2.posix(world2.root)
    world2.attempts = 0
    world2.plan = ['no'] * 10000
    time = Clock()
    log = []
    good = inst.rescue(world2.connect, log.append, root2, pause=time.pause, clock=time.clock)
    check('a head unit that never answers: gives up after 15 minutes and says so',
          not good and 899 <= time.now <= 901 and any('NOT switched off' in line for line in log))
    world2.plan = ['no', 'login']
    try:
        inst.rescue(world2.connect, lambda _: None, root2, pause=time.pause, clock=time.clock)
        check('a wrong password ends the attempts at once', False)
    except inst.LoginError:
        check('a wrong password ends the attempts at once', True)
    off, _ = inst.rescue_commands('')
    check('on the head unit the running service is stopped as uninstall does it',
          'slay -f -Q -s TERM native_service' in off and 'slay -f -Q -s TERM nbt_cluster' in off)
    check('the switch-off deletes nothing', ' rm ' not in ' ' + off and 'rm -' not in off)


class Scripted:
    """A connection for watch(): what "pidin -p HmiMain3D arg" answers, one entry per call. A number = iDrive's
    process, None = iDrive not running, 'drop' = the connection breaks."""
    plugin_log = True
    looks = 0

    def __init__(self, answers):
        self.answers = answers

    def run(self, command, stdin=b'', timeout=120, check=True):
        if command.startswith('test -s '):
            return (0 if Scripted.plugin_log else 1), b'', b''
        Scripted.looks += 1
        if Scripted.sleep_at == Scripted.looks:
            Scripted.clock.now += 600        # the computer slept for 10 minutes
        answer = self.answers.pop(0) if self.answers else 'drop'
        if answer == 'drop':
            raise OSError('connection reset')
        if answer is None:
            return 1, b'', b''
        return 0, ('     pid Arguments\n  %d /opt/hmi/bin/zipped/HmiMain3D -c -ro -rw\n' % answer).encode(), b''

    def close(self):
        pass


def watch_case(connections, plugin_log=True, sleep_at=0):
    """connections: per connection attempt 'no', 'login' or the list of answers of that connection."""
    time = Clock()
    log = []
    Scripted.plugin_log, Scripted.looks, Scripted.sleep_at, Scripted.clock = plugin_log, 0, sleep_at, time

    def connect():
        step = connections.pop(0) if connections else 'no'
        if step == 'no':
            raise inst.InstallError('No connection')
        if step == 'login':
            raise inst.LoginError('Login failed')
        return Scripted(step)
    result = inst.watch(connect, log.append, pause=time.pause, clock=time.clock)
    return result, time.now, log


def test_watch():
    print('--- watch after a restart')
    good, seconds, log = watch_case([[155697] * 100])
    check('a head unit that stays up with the same iDrive: calm after 3 minutes', good and 180 <= seconds <= 190)
    check('  it says so every 30 s', sum('calm for' in line for line in log) == 5)
    good, seconds, log = watch_case([[155697] * 4] + ['no'] * 15 + [[None] * 3 + [200] * 100])
    check('started right before the restart: one lost connection, then calm', good and any('lost: 1 times' in line for line in log))
    check('  the 3 minutes count from when iDrive is there again', seconds >= 20 + 30 + 15 + 180)
    good, seconds, log = watch_case([[100 + i] * 6 for i in range(10)])
    check('a head unit that restarts every 30 s: not calm, ends after the 3rd lost connection',
          not good and any('NOT CALM: connection lost 3 times' in line for line in log))
    good, seconds, log = watch_case([[100] * 10 + [200] * 10 + [300] * 100])
    check('iDrive alone restarts twice: not calm', not good and any('iDrive restarted on its own 2 times' in line for line in log))
    good, seconds, log = watch_case([[100] * 10 + [200] * 100])
    check('iDrive alone restarts once, then 3 minutes of calm: calm, and the count is told',
          good and any('iDrive restarted on its own: 1 times' in line for line in log))
    good, seconds, log = watch_case([])
    check('a head unit that never answers: not calm after 15 minutes', not good and 899 <= seconds <= 902)
    good, seconds, log = watch_case([[155697] * 100])
    check('calm, and the plugin\'s log is there: says the menu entry was loaded in this start',
          good and any('was loaded by iDrive in this start' in line for line in log))
    good, seconds, log = watch_case([[155697] * 100], plugin_log=False)
    check('calm, but no plugin log (no restart since the installation): says this CALM tells nothing about the menu entry',
          good and any('NOT loaded in this start' in line for line in log))
    good, seconds, log = watch_case([[100] * 5 + [None] * 3 + [200] * 5 + [None] * 2 + [300] * 100])
    check('iDrive gone for a moment and back as another process, twice: counted, not calm',
          not good and any('iDrive restarted on its own 2 times' in line for line in log))
    good, seconds, log = watch_case([[100] * 5 + [None] * 3 + [100] * 100])
    check('iDrive not seen for a moment, then the same process: no restart counted, calm 3 minutes after it is back',
          good and any('on its own: 0 times' in line for line in log) and seconds >= 40 + 180)
    good, seconds, log = watch_case([[100] * 200], sleep_at=20)
    check('the computer sleeps 10 minutes between two looks: that time does not count as calm',
          good and seconds >= 95 + 600 + 180)
    try:
        watch_case(['login'])
        check('a wrong password ends the watch at once', False)
    except inst.LoginError:
        check('a wrong password ends the watch at once', True)
    check('the iDrive process number is read from the line pidin prints on the test car', inst.idrive_pid(Scripted([42])) == 42)


class Canned:
    def __init__(self, text):
        self.text = text

    def run(self, command, stdin=b'', timeout=120, check=True):
        self.command = command
        return 0, self.text.encode(), b''


def test_idrive_files():
    print('--- iDrive files')
    same = ('1 10431223 /opt/hmi/bin/zipped/HmiMain3D\n3025422163 39392 /opt/hmi/lib/libAppFramework.A.so\n'
            '3231493398 83020 /opt/hmi/lib/libCoreFramework.A.so\n')
    log = []
    nbt = Canned(same)
    text = inst.idrive_files(nbt, log.append)
    check('the test car\'s files: "as in the test car", and it says HmiMain3D is compared by size only',
          len(log) == 1 and log[0].startswith('iDrive files: as in the test car') and 'HmiMain3D by size only' in log[0])
    log = []
    inst.idrive_files(Canned('         7   10431223 /opt/hmi/bin/zipped/HmiMain3D\n3025422163      39392 '
                             '/opt/hmi/lib/libAppFramework.A.so\n3231493398      83020 /opt/hmi/lib/libCoreFramework.A.so\n'),
                      log.append)
    check('the columns as QNX prints them (padded with spaces): read just the same', log[0].startswith('iDrive files: as in'))
    log = []
    inst.idrive_files(Canned('1 10431223 /opt/hmi/bin/zipped/HmiMain3D\ncksum: no such file\n'), log.append)
    check('only HmiMain3D could be read: "1 of 3 could be compared", not "as in the test car"',
          log == ['iDrive files: 1 of 3 could be compared and are as in the test car; the rest could not be read.'])

    class Broken:
        def run(self, *args, **kwargs):
            raise OSError('connection reset')
    log = []
    broken = inst.idrive_files(Broken(), log.append)
    check('the connection breaks during the comparison: reported as "could not be compared", no exception',
          log == ['iDrive files: could not be compared.'] and 'OSError' in broken)
    check('  only cksum is run, on the three files', nbt.command.count('cksum ') == 3 and 'rm' not in nbt.command)
    check('  the details name each file', text.count('in the test car') >= 3)
    log = []
    inst.idrive_files(Canned(same.replace('83020', '83024')), log.append)
    check('another size of libCoreFramework: "NOT the same", named', 'NOT the same' in log[0] and 'libCoreFramework.A.so' in log[0])
    log = []
    inst.idrive_files(Canned(same.replace('3025422163', '77')), log.append)
    check('same size, another checksum of libAppFramework: "NOT the same", named',
          'NOT the same' in log[0] and 'libAppFramework.A.so' in log[0] and 'libCoreFramework' not in log[0])
    log = []
    inst.idrive_files(Canned(same.replace('1 10431223', '999 10431223')), log.append)
    check('HmiMain3D is compared by size only (no checksum of the test car\'s file)', 'as in the test car' in log[0] and 'NOT' not in log[0])
    log = []
    inst.idrive_files(Canned('cksum: not found\n'), log.append)
    check('no cksum on the head unit: "could not be compared", nothing else', log == ['iDrive files: could not be compared.'])


def test_connection():
    print('--- the connection')

    class BadAuthenticationType(Exception):
        pass
    check('"Authentication failed." (the head unit said no): a wrong password, the attempts end',
          inst.login_rejected(Exception('Authentication failed.')) and inst.login_rejected(BadAuthenticationType('x')))
    check('a login cut off by a restart or timed out: not a wrong password, worth another try',
          not inst.login_rejected(Exception('Authentication failed: transport shut down or saw EOF'))
          and not inst.login_rejected(Exception('Authentication timeout.')))

    import threading
    import time as real

    class Client:
        closed = threading.Event()

        def close(self):
            self.closed.set()
    nbt = inst.Nbt.__new__(inst.Nbt)
    nbt.client = Client()

    def hangs(command, stdin, timeout, check):       # stands for paramiko waiting for the head unit without a limit
        if not nbt.client.closed.wait(5):
            return 'never closed'
        raise OSError('connection closed')
    nbt._run = hangs
    nbt.quick, nbt.HANG_MARGIN = True, 0
    begin = real.monotonic()
    try:
        result = nbt.run('pidin', timeout=0.3)
    except OSError:
        result = 'closed'
    check('a quick connection whose command hangs is closed after the command\'s time, which ends the wait',
          result == 'closed' and 0.2 < real.monotonic() - begin < 3)
    nbt.client.closed.clear()
    nbt._run = lambda command, stdin, timeout, check: 'done'
    check('a command that ends in time: its result, and the connection stays open',
          nbt.run('pidin', timeout=0.3) == 'done' and not real.sleep(0.6) and not nbt.client.closed.is_set())
    nbt.quick = False
    nbt._run = lambda command, stdin, timeout, check: (real.sleep(0.6), 'done')[1]
    check('a normal connection (install, logs) is never closed by that limit',
          nbt.run('x', timeout=0.1) == 'done' and not nbt.client.closed.is_set())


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
        test_connection()
        test_idrive_files()
        test_watch()
        test_install_in_steps(os.path.join(base, 'a'))
        test_rescue(os.path.join(base, 'b'))
    finally:
        shutil.rmtree(base, ignore_errors=True)
    print('ALL OK' if not bad else 'FAILED')
    sys.exit(bad)


if __name__ == '__main__':
    main()
