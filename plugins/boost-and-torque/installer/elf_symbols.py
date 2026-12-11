# SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
# dynamic symbol names in Classic x86 ELF libraries
import struct

HMI_LIBS = ('libAppFramework.A.so', 'libCoreFramework.A.so')
RUNTIME_LIBS = ('libcpp-ne.so.4', 'libc.so.3')


def dynamic_symbols(data):
    if len(data) < 52 or data[:7] != b'\x7fELF\x01\x01\x01':
        raise ValueError('expected a 32-bit little-endian ELF file')
    if struct.unpack_from('<HH', data, 16) != (3, 3):
        raise ValueError('expected an x86 shared object')
    shoff, = struct.unpack_from('<I', data, 32)
    shentsize, shnum = struct.unpack_from('<HH', data, 46)
    if not shoff or shentsize != 40 or shoff + shnum * 40 > len(data):
        raise ValueError('invalid section headers')
    sections = [struct.unpack_from('<10I', data, shoff + i * 40) for i in range(shnum)]
    tables = [section for section in sections if section[1] == 11]
    if len(tables) != 1:
        raise ValueError('expected one dynamic symbol table')
    _, _, _, _, offset, size, link, _, _, entsize = tables[0]
    if entsize != 16 or size % 16 or link >= shnum or offset + size > len(data):
        raise ValueError('invalid dynamic symbol table')
    _, kind, _, _, start, length, _, _, _, _ = sections[link]
    if kind != 3 or start + length > len(data):
        raise ValueError('invalid string table')
    strings = data[start:start + length]
    imports, exports = set(), set()
    for position in range(offset, offset + size, 16):
        name, _, _, info, other, section = struct.unpack_from('<IIIBBH', data, position)
        if not name or info >> 4 not in (1, 2):
            continue
        end = strings.find(b'\0', name)
        if end < 0 or section == 0xffff:
            raise ValueError('invalid dynamic symbol entry')
        symbol = strings[name:end].decode('ascii')
        if section == 0:
            imports.add(symbol)
        elif other & 3 in (0, 3):
            exports.add(symbol)
    return imports, exports
