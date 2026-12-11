# SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
# scoped SSH operations for the boost and torque installer
from pathlib import Path
import sys

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parents[2] / 'installer'))
if (HERE / 'nbt_aa_installer.py').is_file():
    sys.path.insert(0, str(HERE))
import nbt_aa_installer as base

from elf_symbols import HMI_LIBS

DIRECTORY = '/var/opt/hmi/data/rw/Plugins/BoostAndTorque'
LIBRARY = 'libBoostAndTorque.so'
MANIFEST = 'BoostAndTorque.manifest'
FILES = (LIBRARY, 'BoostAndTorque.xml', 'BoostAndTorque_ALL_Texts.zip',
         'BoostAndTorque_ALL_Images.zip', MANIFEST)
FLAGS = ('armed', 'attempt', 'disabled')
SPEED = 'speed'
READER = 'nbt_boost'
WRITABLE = FILES + ('armed', SPEED, READER)
MANAGED = FILES + FLAGS + (SPEED, READER) + tuple(name + '.tmp' for name in FILES + FLAGS + (SPEED, READER))
EXECUTABLE = (LIBRARY, READER)
LOG = '/fs/ram3/nbt-boost-and-torque.log'
READER_LOG = '/fs/ram3/nbt-aa-boost.log'
# the reader runs from RAM like the other programs, started by hand and only for a fixed time
READER_RUN = '/fs/ram3/nbt_boost'
READER_SECONDS = (60, 120, 300, 600)
RECORDS = ('/fs/ram3/nbt-aa-torque', '/fs/ram3/nbt-aa-boost-v2', '/fs/ram3/nbt-boost-and-torque-want')
FRAMEWORK = {name: '/opt/hmi/lib/' + name for name in HMI_LIBS}
MAX_LIBRARY_BYTES = 64 * 1024 * 1024


def managed_path(name):
    if name not in MANAGED:
        raise base.InstallError('Unknown page file: ' + name)
    return DIRECTORY + '/' + name


def reader_command(seconds=None):
    arguments = '--once --verbose' if seconds is None else f'--seconds {seconds}'
    return (f"cp '{managed_path(READER)}' '{READER_RUN}' && chmod 700 '{READER_RUN}' && "
            f"LD_LIBRARY_PATH=/opt/sys/lib:/lib:/usr/lib '{READER_RUN}' {arguments} 2>&1")


def allowed_commands():
    commands = {f"{verb} '{DIRECTORY}'" for verb in ('mkdir', 'chmod 0755', 'rmdir',
                                                    'test -L', 'test -e', 'test -d')}
    for name in MANAGED:
        path = managed_path(name)
        commands.update(f"{verb} '{path}'" for verb in ('rm -f', 'test -L', 'test -e', 'test -f'))
    for name in WRITABLE:
        path = managed_path(name)
        temporary = path + '.tmp'
        mode = '0755' if name in EXECUTABLE else '0644'
        commands.update((f"cat > '{temporary}'", f"cat '{temporary}'",
                         f"chmod {mode} '{temporary}' && mv '{temporary}' '{path}'"))
    commands.update(f"cat '{path}'" for path in (LOG, READER_LOG, managed_path(SPEED), *RECORDS, *FRAMEWORK.values()))
    commands.add(f"rm -f '{READER_RUN}'")
    commands.add(reader_command())
    commands.update(reader_command(seconds) for seconds in READER_SECONDS)
    commands.update(f"cksum '{path}'" for path in FRAMEWORK.values())
    return frozenset(commands)


class BoostAndTorqueNbt(base.Nbt):
    commands = allowed_commands()

    def run(self, command, stdin=b'', timeout=120, check=True):
        if command not in self.commands:
            raise base.InstallError('Command outside the boost and torque scope: ' + command)
        return self.execute(command, stdin, timeout, check)

    def exists(self, path, kind='-e'):
        code, _, _ = self.run(f"test {kind} '{path}'", check=False)
        if code not in (0, 1):
            raise base.InstallError(f'Could not test {path}: exit {code}')
        return code == 0

    def directory_exists(self):
        if self.exists(DIRECTORY, '-L'):
            raise base.InstallError('Page directory is a symbolic link')
        present = self.exists(DIRECTORY)
        if present and not self.exists(DIRECTORY, '-d'):
            raise base.InstallError('Page path is not a directory')
        return present

    def validate_files(self):
        for name in MANAGED:
            path = managed_path(name)
            if self.exists(path, '-L') or (self.exists(path) and not self.exists(path, '-f')):
                raise base.InstallError('Expected a regular page file: ' + path)

    def remove(self, name):
        self.run(f"rm -f '{managed_path(name)}'")

    def write(self, name, data):
        self.remove(name + '.tmp')
        mode = '0755' if name in EXECUTABLE else '0644'
        self.put(data, managed_path(name), mode)

    def framework_library(self, name):
        path = FRAMEWORK[name]
        _, checksum, _ = self.run(f"cksum '{path}'")
        try:
            crc, size, reported_path = checksum.split(maxsplit=2)
            expected = (int(crc), int(size))
            if reported_path.strip() != path.encode('ascii') or not 0 < expected[1] <= MAX_LIBRARY_BYTES:
                raise ValueError()
        except ValueError as error:
            raise base.InstallError('Invalid checksum for ' + path) from error
        for _ in range(3):
            _, data, _ = self.run(f"cat '{path}'", timeout=300)
            if len(data) == expected[1] and base.posix_cksum(data) == expected[0]:
                return data
        raise base.InstallError('Could not read framework library completely: ' + path)

    def read_log(self, path=LOG):
        code, data, _ = self.run(f"cat '{path}'", check=False)
        return data if code == 0 else None

    def read_record(self, path):
        code, data, _ = self.run(f"cat '{path}'", check=False)
        return data.decode('ascii', 'replace').strip() if code == 0 else None

    def run_reader(self, seconds=None):
        code, data, _ = self.run(reader_command(seconds), timeout=60 if seconds is None else seconds + 60, check=False)
        return code, data

    def read_speed(self):
        path = managed_path(SPEED)
        if self.exists(path, '-L') or not self.exists(path, '-f'):
            return None
        code, data, _ = self.run(f"cat '{path}'", check=False)
        return data if code == 0 else None
