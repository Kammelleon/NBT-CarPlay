"""Checks that every /fs/ram3 path in the package's shell scripts is listed in core/contract.

SPDX-License-Identifier: GPL-3.0-only

  python tools/check/check_shell_names.py

The C programs take these names from core/contract; the shell scripts cannot, so this keeps them in step.
"""
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
DEFINE = re.compile(r'^#define\s+RAM3_\w+\s+"(/fs/ram3[^"]*)"', re.M)
PATH = re.compile(r"/fs/ram3/[A-Za-z0-9._-]+(?:/[A-Za-z0-9._-]+)*")


def listed(root):
    """The listed paths; the RAM disk itself is left out, since every path starts with it."""
    names = {m for h in sorted((root / "core/contract").glob("ram3*.h")) for m in DEFINE.findall(h.read_text())}
    return names - {"/fs/ram3"}


def unknown(path, names):
    """(line number, path) for every /fs/ram3 path in the script that no listed name covers."""
    out = []
    for n, line in enumerate(path.read_text(errors="replace").splitlines(), 1):
        for found in PATH.findall(line):
            if not any(found == name or found.startswith(name + "/") for name in names):
                out.append((n, found))
    return out


def main():
    names = listed(ROOT)
    problems = ["%s:%d: %s is not in core/contract" % (s.relative_to(ROOT).as_posix(), n, p)
                for s in sorted((ROOT / "apps/boot").glob("*.sh")) for n, p in unknown(s, names)]
    print("\n".join(problems + ["shell names: %d not in core/contract" % len(problems)]))
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
