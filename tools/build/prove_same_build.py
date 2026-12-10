"""Build a series of commits with the QNX SDP and check that every built file stays the same.

SPDX-License-Identifier: GPL-3.0-only

  python tools/build/prove_same_build.py BASE NEW [MORE ...] [--keep]

Each commit is compared with the one before it. All are built in one worktree path, so paths compiled into the
programs match, and the build folder's time stamp is masked. An ELF file that still differs is compared function by
function (tools/build/compare_with_release.py), which also ignores the folder in __FILE__. Only files that are not byte
for byte the same are listed. A shell script whose only changes are comment lines counts as the same. Exit code 0
only when every file is the same or has the same machine code.
"""
import argparse
import re
import shutil
import subprocess
import sys
import tempfile
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
WORKTREE = ROOT / "build" / "prove-tree"
OBJDUMP = Path("C:/QNX650/host/win32/x86/usr/bin/ntox86-objdump.exe")
RUN_ID = re.compile(rb"qnx-build-\d{8}T\d{6}")


def git(*args, cwd=ROOT):
    return subprocess.run(["git"] + list(args), cwd=cwd, check=True, capture_output=True, text=True).stdout.strip()


def build(ref, keep_to):
    if WORKTREE.exists():
        git("worktree", "remove", "--force", str(WORKTREE))
    git("worktree", "add", "--detach", str(WORKTREE), ref)
    try:
        subprocess.run(["cmd", "/c", "mklink", "/J", str(WORKTREE / "local"), str(ROOT / "local")],
                       check=True, capture_output=True)
        code = ("import sys; sys.path[0:0] = ['tools/build', 'scripts']; import build_all; "
                "build_all.fetch_nbt_aad(build_all.NBT_AAD); print(build_all.build(None, None))")
        out = subprocess.run([sys.executable, "-c", code], cwd=WORKTREE, capture_output=True, text=True)
        if out.returncode:
            sys.exit("%s: build failed\n%s" % (ref, out.stdout[-3000:] + out.stderr[-3000:]))
        built = Path(out.stdout.strip().splitlines()[-1])
        shutil.copytree(built / "programs", keep_to / "programs")
        shutil.copytree(built / "plugin-resources", keep_to / "plugin-resources")
    finally:
        (WORKTREE / "local").rmdir()
        git("worktree", "remove", "--force", str(WORKTREE))


def shell_code(data):
    """A shell script without its comment lines; the first line (#!) stays."""
    lines = data.replace(b"\r", b"").split(b"\n")
    return lines[:1] + [line for line in lines[1:] if not line.lstrip().startswith(b"#")]


def is_elf(data):
    return data[:4] == b"\x7fELF"


def zip_members(path):
    with zipfile.ZipFile(path) as z:
        return [(i.filename, z.read(i)) for i in z.infolist()]


def same_code(a, b, scratch):
    listings = []
    for path in (a, b):
        listing = scratch / (path.parent.parent.name + "-" + path.name + ".lst")
        with open(listing, "w") as f:
            subprocess.run([str(OBJDUMP), "-d", "--no-show-raw-insn", str(path)], stdout=f, check=True)
        listings.append(listing)
    out = subprocess.run([sys.executable, str(ROOT / "tools/build/compare_with_release.py"),
                          str(a), str(listings[0]), str(b), str(listings[1])], capture_output=True, text=True)
    report = out.stdout
    counts = re.search(r"different: (\d+)\n.*\nonly in the release: (\d+) functions; only in ours: (\d+)", report)
    imports = re.findall(r"^imports only in (?:the release|ours): *(.*)$", report, re.M)
    ok = bool(counts) and counts.groups() == ("0", "0", "0") and not any(imports)
    return ok, report


def compare(old, new, scratch):
    """Prints a line for every file that is not the same; returns how many differ."""
    failed = 0
    names = sorted({p.relative_to(side).as_posix() for side in (old, new) for p in side.rglob("*") if p.is_file()})
    for name in names:
        a, b = old / name, new / name
        if not a.exists() or not b.exists():
            print("MISSING  %s (only in %s)" % (name, new.name if b.exists() else old.name))
            failed += 1
            continue
        da, db = RUN_ID.sub(b"qnx-build-X", a.read_bytes()), RUN_ID.sub(b"qnx-build-X", b.read_bytes())
        if da == db or (name.endswith(".zip") and zip_members(a) == zip_members(b)):
            continue
        if name.endswith(".sh") and shell_code(da) == shell_code(db):
            print("comments %s (only comment lines differ)" % name)
            continue
        if is_elf(da) and is_elf(db):
            ok, report = same_code(a, b, scratch)
            if ok:
                print("code     %s (bytes differ, machine code the same)" % name)
                continue
            print("DIFFERS  %s\n%s" % (name, report))
        else:
            print("DIFFERS  %s" % name)
        failed += 1
    print("%d files, %d differ" % (len(names), failed))
    return failed


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("commits", nargs="+", help="two or more commits; each is compared with the one before")
    parser.add_argument("--keep", action="store_true", help="keep the builds in build/prove-*")
    args = parser.parse_args()
    if len(args.commits) < 2:
        parser.error("give at least two commits")
    scratch = Path(tempfile.mkdtemp(prefix="prove-", dir=ROOT / "build"))
    builds = []
    for ref in args.commits:
        short = git("rev-parse", "--short", ref)
        print("building %s" % short, flush=True)
        builds.append(scratch / short)
        build(ref, builds[-1])
    failed = 0
    for old, new in zip(builds, builds[1:]):
        print("== %s -> %s" % (old.name, new.name))
        failed += compare(old, new, scratch)
    if not args.keep:
        shutil.rmtree(scratch)
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
