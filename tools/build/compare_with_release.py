"""How far a program built with the open QNX toolchain agrees with the release's binary of the same source.

SPDX-License-Identifier: GPL-3.0-only

  python tools/build/compare_with_release.py <release ELF> <its objdump -d> <our ELF> <its objdump -d> [--show NAME]...

Both disassemblies come from the toolchain's objdump (-d --no-show-raw-insn). Every function is reduced to what does
not depend on where the linker put things: branch targets inside the function become offsets, calls keep the callee's
name, addresses of named data become the name, addresses in the read-only data become the text they point at, any
other address of the program becomes ADDR. Three things the compiler numbers or names by its surroundings are made
equal as well: the number after a static variable's name (name.1234, counted over all declarations seen), the number
of a function's specialised copy (T.123), and the folder in a source file's name (__FILE__ in a message). Functions
are then matched by name (several static ones of one name, and the T copies: by content) and compared line by line.

What it shows: for a function that is the same, the compiler, its flags and every declaration, constant and structure
layout that function uses gave the release's machine code. What it does not show: anything about functions that
differ (listed, to be read), or about the libraries on the head unit.
"""
import argparse
import re
import struct
import sys
from collections import defaultdict


class Elf:
    def __init__(self, path):
        self.data = data = open(path, "rb").read()
        if data[:6] != b"\x7fELF\x01\x01":
            raise SystemExit("%s: not a 32-bit little-endian ELF" % path)
        shoff, = struct.unpack_from("<I", data, 0x20)
        shentsize, shnum, shstrndx = struct.unpack_from("<HHH", data, 0x2e)
        raw = [struct.unpack_from("<10I", data, shoff + i * shentsize) for i in range(shnum)]
        names = raw[shstrndx]
        self.sections = {}
        for s in raw:
            name = data[names[4] + s[0]:data.index(b"\0", names[4] + s[0])].decode()
            self.sections[name] = s   # name type flags addr offset size link info align entsize
        self.low = min(s[3] for s in raw if s[3])
        self.high = max(s[3] + s[5] for s in raw if s[3])
        self.objects = {}   # address -> name, of data symbols (every byte of small ones)
        self.imports = set()
        for table, strings in ((".symtab", ".strtab"), (".dynsym", ".dynstr")):
            if table not in self.sections:
                continue
            t, st = self.sections[table], self.sections[strings]
            for at in range(t[4], t[4] + t[5], 16):
                name, value, size, info, _, shndx = struct.unpack_from("<IIIBBH", data, at)
                text = data[st[4] + name:data.index(b"\0", st[4] + name)].decode("latin-1")
                if table == ".dynsym" and shndx == 0 and text:
                    self.imports.add(text)
                if info & 15 == 1 and value and text:   # STT_OBJECT
                    for k in range(min(size, 4096) or 1):
                        self.objects.setdefault(value + k, text if not k else "%s+%d" % (text, k))

    def describe(self, address):
        """An address of the program as something that is the same in both builds, or None if it is no address."""
        if not self.low <= address < self.high:
            return None
        if address in self.objects:
            return "{%s}" % NUMBERED.sub(r"\1", self.objects[address])
        for name in (".rodata", ".rodata.str1.1", ".rodata.str1.4"):
            s = self.sections.get(name)
            if s and s[3] <= address < s[3] + s[5]:
                at = s[4] + address - s[3]
                end = self.data.find(b"\0", at, at + 300)
                chunk = self.data[at:end if end >= 0 else at + 300]
                if chunk and all(32 <= c < 127 or c in (9, 10) for c in chunk):
                    string = chunk.decode().replace("\n", "\\n")
                    if SOURCE.match(string):
                        string = string.replace("\\", "/").rsplit("/", 1)[-1]
                    return '"%s"' % string
                return "RODATA"
        return "ADDR"


LABEL = re.compile(r"^([0-9a-f]+) <(.+)>:$")
INSN = re.compile(r"^\s*([0-9a-f]+):\t(.*)$")
TARGET = re.compile(r"\b([0-9a-f]+) <([^>+]+)(?:\+0x([0-9a-f]+))?>")
HEX = re.compile(r"\b0x([0-9a-f]+)\b")
NUMBERED = re.compile(r"^([A-Za-z_]\w*)\.\d+(?=$|\+)")
SOURCE = re.compile(r"^[\w:./\\ -]+\.[ch]$")
COPY = re.compile(r"^T\.\d+$")


def functions(elf, listing):
    """name -> [normalized lines] for every function of the disassembly, in address order."""
    found, name, lines = defaultdict(list), None, None

    def norm(text, start):
        text = re.sub(r"\s+", " ", text.strip())

        def target(m):
            symbol, off = m.group(2), int(m.group(3) or "0", 16)
            if symbol == name:
                return "<.+%x>" % off
            symbol = "T.n" if COPY.match(symbol) else NUMBERED.sub(r"\1", symbol)
            return "<%s>" % symbol if not off else "<%s+%x>" % (symbol, off)

        text = TARGET.sub(target, text)

        def address(m):
            what = elf.describe(int(m.group(1), 16))
            return what if what else m.group(0)

        return HEX.sub(address, text)

    for line in open(listing, encoding="latin-1"):
        line = line.rstrip("\n")
        m = LABEL.match(line)
        if m:
            name, lines = m.group(2), []
            found["T.n" if COPY.match(name) else NUMBERED.sub(r"\1", name)].append(lines)
            continue
        m = INSN.match(line)
        if m and lines is not None:
            lines.append(norm(m.group(2), 0))
    return found


def trim(lines):
    """Without the padding between functions (nop, lea 0x0(%esi),%esi and the like), which is the linker's."""
    lines = list(lines)
    while lines and (lines[-1].startswith(("nop", "xchg %ax,%ax", "lea 0x0(%e", "data16", "mov %esi,%esi"))
                     or lines[-1] in ("lea 0x0(%esi,%eiz,1),%esi", "lea 0x0(%edi,%eiz,1),%edi")):
        lines.pop()
    return lines


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("release")
    parser.add_argument("release_listing")
    parser.add_argument("ours")
    parser.add_argument("ours_listing")
    parser.add_argument("--show", action="append", default=[], help="print both versions of this function")
    parser.add_argument("--list", type=int, default=60, help="how many differing functions to name")
    args = parser.parse_args()
    a_elf, b_elf = Elf(args.release), Elf(args.ours)
    a, b = functions(a_elf, args.release_listing), functions(b_elf, args.ours_listing)
    same = differ = 0
    same_lines = differ_lines = 0
    different, only_a, only_b = [], [], []
    for name in sorted(set(a) | set(b)):
        xs, ys = [trim(x) for x in a.get(name, [])], [trim(y) for y in b.get(name, [])]
        for x in list(xs):   # several static functions of one name: equal ones first
            if x in ys:
                xs.remove(x)
                ys.remove(x)
                same += 1
                same_lines += len(x)
        for x, y in zip(xs, ys):
            differ += 1
            differ_lines += len(x)
            changed = sum(1 for p, q in zip(x, y) if p != q) + abs(len(x) - len(y))
            different.append((name, len(x), len(y), changed, x, y))
        only_a += [(name, len(x)) for x in xs[len(ys):]]
        only_b += [(name, len(y)) for y in ys[len(xs):]]
    total = same + differ
    print("functions in both: %d; the same machine code: %d (%.1f %%), different: %d"
          % (total, same, 100.0 * same / max(total, 1), differ))
    print("instructions in the functions that are the same: %d of %d (%.1f %%)"
          % (same_lines, same_lines + differ_lines, 100.0 * same_lines / max(same_lines + differ_lines, 1)))
    print("only in the release: %d functions; only in ours: %d" % (len(only_a), len(only_b)))
    print("  release only: " + " ".join(n for n, _ in only_a[:80]))
    print("  ours only:    " + " ".join(n for n, _ in only_b[:80]))
    print("imports only in the release: " + " ".join(sorted(a_elf.imports - b_elf.imports)))
    print("imports only in ours:        " + " ".join(sorted(b_elf.imports - a_elf.imports)))
    print("different functions (name, instructions release / ours, lines that differ):")
    for name, la, lb, changed, _, _ in sorted(different, key=lambda d: d[0])[:args.list]:
        print("  %-40s %5d %5d %5d" % (name, la, lb, changed))
    if len(different) > args.list:
        print("  ... and %d more" % (len(different) - args.list))
    for wanted in args.show:
        for name, _, _, _, x, y in different:
            if name == wanted:
                print("=== %s: release | ours (first lines that differ marked)" % name)
                for i in range(max(len(x), len(y))):
                    p, q = x[i] if i < len(x) else "", y[i] if i < len(y) else ""
                    print("%s %-58s | %s" % (" " if p == q else "!", p[:58], q[:58]))
    return 0


if __name__ == "__main__":
    sys.exit(main())
