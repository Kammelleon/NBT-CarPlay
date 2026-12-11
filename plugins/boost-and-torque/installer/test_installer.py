# SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
# exercise page installation against a local head unit tree
from contextlib import redirect_stdout
from io import StringIO
import os
from pathlib import Path
import shlex
import shutil
import struct
import subprocess
from tempfile import TemporaryDirectory
import unittest
from unittest.mock import patch

import boost_and_torque_installer as installer
from remote import BoostAndTorqueNbt, DIRECTORY, FILES, FRAMEWORK, HERE, LIBRARY, LOG, MANIFEST, base
from remote import READER, READER_RUN, reader_command


def elf(defined=(), undefined=()):
    strings = bytearray(b'\0')
    symbols = bytearray(16)
    for section, names in ((1, defined), (0, undefined)):
        for name in names:
            symbols.extend(struct.pack('<IIIBBH', len(strings), 0, 0, 0x12, 0, section))
            strings.extend(name.encode('ascii') + b'\0')
    offsets = (52, 52 + len(symbols), 52 + len(symbols) + len(strings))
    header = bytearray(b'\x7fELF\x01\x01\x01' + bytes(45))
    struct.pack_into('<HH', header, 16, 3, 3)
    struct.pack_into('<I', header, 32, offsets[2])
    struct.pack_into('<HH', header, 46, 40, 3)
    table = struct.pack('<10I', 0, 11, 0, 0, offsets[0], len(symbols), 2, 0, 4, 16)
    names = struct.pack('<10I', 0, 3, 0, 0, offsets[1], len(strings), 0, 0, 1, 0)
    return header + symbols + strings + bytes(40) + table + names


class FakeNbt(BoostAndTorqueNbt):
    def __init__(self, root):
        self.root_dir = root
        self.sent = []
        self.dry_run = False
        self.corrupt = None
        self.shell = shutil.which('sh') or Path('C:/Program Files/Git/bin/bash.exe')

    def execute(self, command, stdin, timeout, check):
        self.sent.append(command)
        if self.corrupt and command == f"cat > '{DIRECTORY}/{self.corrupt}.tmp'":
            stdin += b'corrupt'
        root = self.root_dir.as_posix()
        if os.name == 'nt':
            root = '/' + root[0].lower() + root[2:]
        local = command.replace("'/", "'" + root + '/')
        result = subprocess.run([self.shell, '-c', local], input=stdin, capture_output=True, timeout=timeout)
        if check and result.returncode:
            raise base.InstallError(result.stderr.decode(errors='replace'))
        out = result.stdout
        if command.startswith('cksum '):
            out = out.replace((' ' + root + '/').encode(), b' /', 1)
        return result.returncode, out, result.stderr


class InstallerTest(unittest.TestCase):
    def setUp(self):
        scratch = TemporaryDirectory(dir=HERE)
        self.addCleanup(scratch.cleanup)
        self.scratch = Path(scratch.name)
        self.nbt = FakeNbt(self.scratch / 'car')
        self.log = []
        self.car(DIRECTORY).parent.mkdir(parents=True)
        self.car('/opt/hmi/lib').mkdir(parents=True)
        for path, symbol in zip(FRAMEWORK.values(), ('app_export', 'core_export')):
            self.car(path).write_bytes(elf(defined=[symbol]))
        payload = self.scratch / 'payload'
        payload.mkdir()
        for name in FILES:
            (payload / name).write_bytes(name.encode() + bytes(range(256)))
        (payload / READER).write_bytes(b'#!/bin/sh\necho "reader $*"\nexit 5\n')
        self.car('/fs/ram3').mkdir(parents=True)
        (payload / LIBRARY).write_bytes(elf(defined=['pluginAppInfo'], undefined=['app_export', 'core_export', 'open']))
        (payload / 'symbols.txt').write_text('libAppFramework.A.so app_export\n'
                                             'libCoreFramework.A.so core_export\nlibc.so.3 open\n', encoding='ascii')
        self.providers, self.files = installer.load_payload(payload, install=True)

    def car(self, path):
        return self.nbt.root_dir / path.lstrip('/')

    def install(self):
        installer.install(self.nbt, self.providers, self.files, self.log.append)

    def test_install_uninstall_and_scope(self):
        self.install()
        installed = self.car(DIRECTORY)
        for name, data in self.files.items():
            path = installed / name
            self.assertEqual(path.read_bytes(), data)
            if os.name != 'nt':
                self.assertEqual(path.stat().st_mode & 0o777, 0o755 if name in (LIBRARY, READER) else 0o644)
        if os.name != 'nt':
            self.assertEqual(installed.stat().st_mode & 0o777, 0o755)
        writes = [command for command in self.nbt.sent if command.startswith('cat >')]
        self.assertEqual(writes, [f"cat > '{DIRECTORY}/{name}.tmp'" for name in FILES + (READER, 'armed')])
        self.assertTrue(self.nbt.sent[-1].endswith(f"'{DIRECTORY}/armed'"))
        start = len(self.nbt.sent)
        installer.uninstall(self.nbt, self.log.append)
        first_remove = next(command for command in self.nbt.sent[start:] if command.startswith('rm '))
        self.assertEqual(first_remove, f"rm -f '{DIRECTORY}/{MANIFEST}'")
        self.assertEqual(self.nbt.sent[-1], f"rmdir '{DIRECTORY}'")
        self.assertFalse(installed.exists())
        for command in self.nbt.sent:
            for path in (word for word in shlex.split(command) if word.startswith('/')):
                if path in FRAMEWORK.values():
                    self.assertTrue(command.startswith(('cat ', 'cksum ')), command)
                elif path == READER_RUN:
                    self.assertEqual(command, f"rm -f '{READER_RUN}'")
                else:
                    self.assertTrue(path == DIRECTORY or path.startswith(DIRECTORY + '/'), command)
        with self.assertRaises(base.InstallError):
            self.nbt.run("rm -f '/opt/hmi/lib/libAppFramework.A.so'")

    def test_reinstall_after_disabled(self):
        self.install()
        directory = self.car(DIRECTORY)
        for name in ('disabled', 'attempt', 'attempt.tmp', 'disabled.tmp'):
            (directory / name).touch()
        self.install()
        self.assertEqual({path.name for path in directory.iterdir()}, set(FILES) | {'armed', READER})

    def test_boost_reader(self):
        output = self.scratch / 'logs'
        with self.assertRaises(base.InstallError):
            installer.run_reader(self.nbt, output, log=self.log.append)
        self.install()
        self.assertEqual(installer.run_reader(self.nbt, output, log=self.log.append), 5)
        self.assertEqual(self.nbt.sent[-1], reader_command())
        self.assertIn('reader --once --verbose', self.log)
        self.assertIn('exit 5: timeout, refusal or implausible pressure', self.log)
        saved = next(output.glob('nbt-boost-once-*.txt')).read_text()
        self.assertTrue(saved.startswith('reader --once --verbose') and saved.endswith('pressure\n'), saved)
        installer.run_reader(self.nbt, output, 60, self.log.append)
        self.assertIn('reader --seconds 60', self.log)
        with self.assertRaises(base.InstallError):
            self.nbt.run(reader_command(61))
        (self.car('/fs/ram3') / 'nbt-aa-torque').write_bytes(b'7 123456 387\n')
        installer.status(self.nbt, self.log.append)
        self.assertIn('nbt-aa-torque = 7 123456 387', self.log)
        self.assertIn('nbt-aa-boost-v2 = absent', self.log)
        installer.uninstall(self.nbt, self.log.append)
        self.assertFalse((self.car('/fs/ram3') / 'nbt_boost').exists())

    def test_speed_command(self):
        self.install()
        speed = self.car(DIRECTORY) / 'speed'
        output = StringIO()
        with patch.object(installer.base, 'paramiko', True), patch.object(installer.getpass, 'getpass'), \
                patch.object(installer, 'BoostAndTorqueNbt', return_value=self.nbt), \
                patch.object(self.nbt, 'close'), redirect_stdout(output):
            for value, level in zip(('1', '2', '3', 'slow', 'normal', 'fast'), (1, 2, 3, 1, 2, 3)):
                installer.main(['speed', value])
                self.assertEqual(speed.read_bytes(), f'{level}\n'.encode())
            self.assertEqual(output.getvalue().splitlines()[-1], 'speed = 3 (fast)')
        self.assertIn(f"cat > '{DIRECTORY}/speed.tmp'", self.nbt.sent)
        self.install()
        self.assertEqual(speed.read_bytes(), b'3\n')
        installer.status(self.nbt, self.log.append)
        self.assertIn('speed = 3 (fast)', self.log)
        speed.write_bytes(b'3')
        installer.status(self.nbt, self.log.append)
        self.assertEqual(self.log[-2], 'speed = 2 (normal)')
        speed.with_suffix('.tmp').touch()
        installer.uninstall(self.nbt, self.log.append)
        self.assertFalse(speed.parent.exists())

    def test_speed_requires_level_and_existing_plugin(self):
        for args in (['speed'], ['speed', '4'], ['status', 'fast']):
            with patch('sys.stderr'), self.assertRaises(SystemExit) as result:
                installer.main(args)
            self.assertEqual(result.exception.code, 2)
        with self.assertRaises(base.InstallError):
            installer.set_speed(self.nbt, 1)
        self.assertFalse(self.car(DIRECTORY).exists())

    def test_missing_symbol_is_read_only(self):
        self.car(FRAMEWORK['libCoreFramework.A.so']).write_bytes(elf(undefined=['core_export']))
        with self.assertRaisesRegex(base.InstallError, 'Missing framework symbols: core_export'):
            self.install()
        self.assertFalse(self.car(DIRECTORY).exists())
        self.assertTrue(all(command.startswith(('cat ', 'cksum ')) for command in self.nbt.sent))

    def test_readback_failure_leaves_manifest_and_armed_absent(self):
        self.install()
        self.nbt.corrupt = 'BoostAndTorque.xml'
        with self.assertRaisesRegex(base.InstallError, 'Read-back mismatch'):
            self.install()
        self.assertFalse((self.car(DIRECTORY) / MANIFEST).exists())
        self.assertFalse((self.car(DIRECTORY) / 'armed').exists())

    def test_status_and_logs(self):
        self.install()
        log_file = self.car(LOG)
        log_file.parent.mkdir(parents=True, exist_ok=True)
        log_file.write_bytes(''.join(f'line {i}\n' for i in range(25)).encode())
        installer.status(self.nbt, self.log.append)
        self.assertEqual(self.log[-5:-1],
                         ['armed = present', 'attempt = absent', 'disabled = absent', 'speed = 2 (normal)'])
        self.assertEqual(self.log[-1].splitlines(), [f'line {i}' for i in range(5, 25)])
        installer.save_logs(self.nbt, self.scratch / 'logs', self.log.append)
        self.assertEqual((self.scratch / 'logs' / log_file.name).read_bytes(), log_file.read_bytes())
        self.assertFalse((self.scratch / 'logs' / 'nbt-aa-boost.log').exists())
        (log_file.parent / 'nbt-aa-boost.log').write_bytes(b'nbt_boost: requests=39\n')
        installer.save_logs(self.nbt, self.scratch / 'logs', self.log.append)
        self.assertEqual((self.scratch / 'logs' / 'nbt-aa-boost.log').read_bytes(), b'nbt_boost: requests=39\n')


if __name__ == '__main__':
    if not unittest.main(exit=False, verbosity=2).result.wasSuccessful():
        raise SystemExit(1)
    print('ALL OK')
