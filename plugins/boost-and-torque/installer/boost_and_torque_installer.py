# SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
# install and inspect the standalone BoostAndTorque plugin
import argparse
import getpass
from pathlib import Path
import sys
import time

from remote import BoostAndTorqueNbt, DIRECTORY, FILES, FLAGS, HERE, LIBRARY, LOG, MANIFEST, SPEED, base
from remote import READER, READER_LOG, READER_RUN, READER_SECONDS, RECORDS, managed_path
from elf_symbols import HMI_LIBS, RUNTIME_LIBS, dynamic_symbols

SPEED_NAMES = ('slow', 'normal', 'fast')
SPEED_LEVELS = {name: level for level, name in enumerate(SPEED_NAMES, 1)}
SPEED_LEVELS.update({str(level): level for level in SPEED_LEVELS.values()})
READER_EXITS = {0: 'completed', 2: 'invalid arguments', 3: 'MOST startup, link or send failure',
                4: 'diagnostic tunnel 06F0 is not in the MOST registry',
                5: 'timeout, refusal or implausible pressure',
                6: 'local error: another reader is running, or a RAM file failed'}


def load_payload(directory, install=False):
    try:
        library = (directory / LIBRARY).read_bytes()
        imports, exports = dynamic_symbols(library)
        providers = {}
        for line in (directory / 'symbols.txt').read_text(encoding='ascii').splitlines():
            provider, symbol = line.split()
            if provider not in HMI_LIBS + RUNTIME_LIBS or symbol in providers:
                raise ValueError('invalid provider or duplicate symbol: ' + line)
            providers[symbol] = provider
        if providers.keys() != imports or 'pluginAppInfo' not in exports:
            raise ValueError('symbols.txt does not match the BoostAndTorque library')
        files = {LIBRARY: library}
        if install:
            files.update({name: (directory / name).read_bytes() for name in FILES + (READER,) if name != LIBRARY})
            if not all(files.values()):
                raise ValueError('empty plugin file')
        return providers, files
    except (OSError, ValueError) as error:
        raise base.InstallError(f'Invalid payload in {directory}: {error}') from error


def check(nbt, providers, log=print):
    required = {symbol for symbol, provider in providers.items() if provider in HMI_LIBS}
    try:
        available = set()
        for name in HMI_LIBS:
            available.update(dynamic_symbols(nbt.framework_library(name))[1])
    except ValueError as error:
        raise base.InstallError(f'Invalid head unit framework library: {error}') from error
    missing = required - available
    if missing:
        raise base.InstallError('Missing framework symbols: ' + ', '.join(sorted(missing)))
    log(f'Framework check passed ({len(required)} imports).')


def install(nbt, providers, files, log=print):
    check(nbt, providers, log)
    if not nbt.directory_exists():
        nbt.run(f"mkdir '{DIRECTORY}'")
    nbt.validate_files()
    nbt.remove(MANIFEST)
    nbt.remove('armed')
    nbt.run(f"chmod 0755 '{DIRECTORY}'")
    for name in FILES + (READER,):
        nbt.write(name, files[name])
    nbt.run(f"rm -f '{READER_RUN}'", check=False)   # a RAM copy of an older reader
    for name in ('disabled', 'attempt', 'disabled.tmp', 'attempt.tmp'):
        nbt.remove(name)
    nbt.write('armed', b'1\n')
    log('BoostAndTorque installed and armed.')


def uninstall(nbt, log=print):
    if nbt.directory_exists():
        nbt.validate_files()
        nbt.remove(MANIFEST)
        for name in FILES[:-1] + FLAGS + (SPEED, READER):
            nbt.remove(name)
        for name in FILES + FLAGS + (SPEED, READER):
            nbt.remove(name + '.tmp')
        nbt.run(f"rm -f '{READER_RUN}'")
        nbt.run(f"rmdir '{DIRECTORY}'")
    log('BoostAndTorque is uninstalled.')


def describe_speed(level):
    return f'speed = {level} ({SPEED_NAMES[level - 1]})'


def set_speed(nbt, level, log=print):
    if not nbt.directory_exists():
        raise base.InstallError('Install BoostAndTorque before setting its speed')
    nbt.validate_files()
    nbt.write(SPEED, f'{level}\n'.encode('ascii'))
    log(describe_speed(level))


def status(nbt, log=print):
    for path in RECORDS:
        log(f'{Path(path).name} = {nbt.read_record(path) or "absent"}')
    installed = nbt.directory_exists()
    for name in FLAGS:
        present = installed and nbt.exists(managed_path(name))
        log(f'{name} = {"present" if present else "absent"}')
    speed = nbt.read_speed() if installed else None
    log(describe_speed(int(speed) if speed in (b'1\n', b'2\n', b'3\n') else 2))
    data = nbt.read_log()
    if data is None:
        log('Boost and torque log unavailable.')
    else:
        log('\n'.join(data.decode('utf-8', 'replace').splitlines()[-20:]))


def save_logs(nbt, output, log=print):
    data = nbt.read_log()
    if data is None:
        raise base.InstallError('Boost and torque log unavailable')
    output.mkdir(parents=True, exist_ok=True)
    target = output / Path(LOG).name
    target.write_bytes(data)
    log(f'Saved {target}')
    reader = nbt.read_log(READER_LOG)
    if reader is not None:
        target = output / Path(READER_LOG).name
        target.write_bytes(reader)
        log(f'Saved {target}')


def run_reader(nbt, output, seconds=None, log=print):
    """Start nbt_boost by hand: one read of both pressures, or continuous reads for a fixed time while the page is open."""
    if not nbt.directory_exists() or not nbt.exists(managed_path(READER), '-f'):
        raise base.InstallError('Install BoostAndTorque before running the boost reader')
    nbt.validate_files()
    code, data = nbt.run_reader(seconds)
    result = f'exit {code}: {READER_EXITS.get(code, "unknown")}'
    output.mkdir(parents=True, exist_ok=True)
    target = output / f'nbt-boost-{"once" if seconds is None else "run"}-{time.strftime("%H%M%S")}.txt'
    target.write_bytes(data + ('\n' + result + '\n').encode('ascii'))
    log(data.decode('utf-8', 'replace').rstrip())
    log(result)
    log(f'Saved {target}')
    return code


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('command', choices=('check', 'install', 'uninstall', 'status', 'logs', 'speed',
                                            'boost-once', 'boost-run'))
    parser.add_argument('level', nargs='?', choices=tuple(SPEED_LEVELS))
    parser.add_argument('--host', default=base.DEFAULT_HOST)
    parser.add_argument('--port', type=int, default=22)
    parser.add_argument('--user', default='root')
    parser.add_argument('--payload', type=Path, default=HERE / 'payload')
    parser.add_argument('--output', type=Path, default=Path('boost-and-torque-logs'))
    parser.add_argument('--seconds', type=int, choices=READER_SECONDS, default=120, help='length of boost-run')
    args = parser.parse_args(argv)
    if (args.command == 'speed') != (args.level is not None):
        parser.error('specify a level only with speed')
    try:
        if args.command in ('check', 'install'):
            providers, files = load_payload(args.payload, install=args.command == 'install')
        if base.paramiko is None:
            raise base.InstallError('Install Paramiko 3.x to connect to the head unit')
        nbt = BoostAndTorqueNbt(args.host, args.port, args.user,
                           password=getpass.getpass(f'Password for {args.user}@{args.host}: '))
        try:
            if args.command == 'check':
                check(nbt, providers)
            elif args.command == 'install':
                install(nbt, providers, files)
            elif args.command == 'logs':
                save_logs(nbt, args.output)
            elif args.command == 'uninstall':
                uninstall(nbt)
            elif args.command == 'speed':
                set_speed(nbt, SPEED_LEVELS[args.level])
            elif args.command == 'boost-once':
                run_reader(nbt, args.output)
            elif args.command == 'boost-run':
                run_reader(nbt, args.output, args.seconds)
            else:
                status(nbt)
        finally:
            nbt.close()
    except (base.InstallError, OSError) as error:
        sys.exit(f'Error: {error}')


if __name__ == '__main__':
    main()
