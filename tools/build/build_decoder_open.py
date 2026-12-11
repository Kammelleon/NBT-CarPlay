"""nbt_decoder with the open QNX 6.5.0 x86 toolchain (GCC 4.4.2 from the GNU sources, no QNX SDP).

SPDX-License-Identifier: GPL-3.0-only

  python tools/build/build_decoder_open.py <work folder> [--source <tree>] [--layout single|split] [--yasm <yasm 1.3.0>]
                                       [--release <its nbt_decoder>] [--ffmpeg-from <earlier work folder>]

The steps are not written by hand: tools/build/ffmpeg_qnx.py's add_ffmpeg() prepares FFmpeg (its files SHA-256 checked, its
assembly assembled with yasm 1.3.0) and tools/build/build_qnx.py's own ffmpeg() runs against a builder that sends every
command into the toolchain's container (qnx-open-host, the toolchain at /opt/qnx-open, the work folder at /w), so the
files, their order, the probes and the flags are the official build's; nbt_decoder's own compile is build_qnx.py's
line. What differs is on the compiler's command line: qcc's "-V4.4.2,gcc_ntox86" becomes the cross gcc with the
processor qcc builds for, "-Wc,X" becomes "X", and -I / -L for what the open sysroot lacks (tools/build/
build_carplay_open.py: its 64 bit types' alignment above all).
--source takes apps/decoder from another tree (the release's commit, to compare what the toolchain makes of
the same source with the release's binary: tools/build/compare_with_release.py).
--layout: single compiles nbt_decoder.c alone. Split compiles build_qnx.DECODER and requires its parts and headers.
Without --layout, use split when --source is this repository (the default source) and single for another tree.
An explicit --layout split checks its files before staging.
--yasm: a yasm 1.3.0 already on this computer instead of the official yasm-1.3.0-win64.exe ffmpeg_qnx.py downloads.
--release: the release's nbt_decoder; the build fails if ours imports a name that one does not (a name the head unit's
libraries are not known to have).
--ffmpeg-from: FFmpeg's libraries as an earlier run of this script built them (the same ones for the release's source and
for a changed one).

Experimental: the sysroot's headers are hand-written and the result is not validated against an SDP build
(tools/build/compare_with_release.py says how far the machine code agrees with the release's).
"""
import argparse
import shlex
import shutil
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import build_qnx  # noqa: E402
import ffmpeg_qnx  # noqa: E402
from build_all import ROOT, Stage, text  # noqa: E402
from build_carplay_open import EXTRA_HEADERS, STUB_SH, T  # noqa: E402

# what qcc -V4.4.2,gcc_ntox86 builds for: with it the open toolchain gives the release's machine code for 89 % of
# nbt_carplay's functions (with -mtune=i386, the cross gcc's own default, for 3 %)
CPU = "-march=i386 -mtune=generic"
IMAGE = "qnx-open-host"
# What the open sysroot lacks for FFmpeg, from the release's own machine code (tools/build/compare_with_release.py):
# - lrintf, llrint, llrintf, strerror_r: FFmpeg's probes ask for them (HAVE_LRINTF ...). The release's write_number and
#   av_d2q round in line (fistp) where the fallback for a missing llrint calls rint(), and its av_strerror calls
#   strerror_r: the SDP has them. Without them our program would import rint, which the release does not.
# - _SC_NPROCESSORS_ONLN: the release's av_cpu_count is sysconf(0x5b).
DECODER_HEADERS = {
    "math.h": """#ifndef NBT_OPEN_EXTRA_MATH_H
#define NBT_OPEN_EXTRA_MATH_H
#include_next <math.h>
long lrintf(float);
long long llrint(double);
long long llrintf(float);
#endif
""",
    "string.h": """#ifndef NBT_OPEN_EXTRA_STRING_H
#define NBT_OPEN_EXTRA_STRING_H
#include_next <string.h>
int strerror_r(int, char *, size_t);
#endif
""",
    "unistd.h": """#ifndef NBT_OPEN_EXTRA_UNISTD_H
#define NBT_OPEN_EXTRA_UNISTD_H
#include_next <unistd.h>
#ifndef _SC_NPROCESSORS_ONLN
#define _SC_NPROCESSORS_ONLN 91
#endif
#endif
""",
}
DECODER_STUBS = {"libm.so.2": ["lrintf", "llrint", "llrintf"], "libc.so.3": ["strerror_r"]}
# The note qcc's link puts into a program, as in the release's nbt_decoder (section .note, 24 bytes: owner "QNX",
# type 3 = the main thread's stack, size 0 = the default, 4096 bytes of it there from the start)
QNX_NOTE = r'''__asm__(".section .note,\"a\",@note\n.long 4, 8, 3\n.asciz \"QNX\"\n.long 0, 0x1000\n.previous");
'''
VOLUME = "qnxopen-opt:/opt/qnx-open"


class Container:
    """The toolchain's container, kept running for the whole build; every command is one docker exec."""

    def __init__(self, work):
        self.id = subprocess.run(["docker", "run", "-d", "--rm", "--platform", "linux/amd64", "-v", "%s:/w" % work,
                                  "-v", VOLUME, IMAGE, "sleep", "14400"], stdout=subprocess.PIPE,
                                 check=True).stdout.decode().strip()

    def run(self, line, cwd="/w"):
        done = subprocess.run(["docker", "exec", "-w", cwd, self.id, "sh", "-c",
                               "PATH=/opt/qnx-open/bin:$PATH; LC_ALL=C; export LC_ALL; " + line],
                              stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        return done.returncode, done.stdout.decode(errors="replace")

    def stop(self):
        subprocess.run(["docker", "stop", "-t", "1", self.id], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)


class Builder:
    """What build_qnx's steps need of its Builder; every command runs in the container."""

    def __init__(self, work, container, cpu, log):
        self.work, self.out = work, work / "out"
        self.qcc, self.ar = "QCC", "AR"
        self.container, self.cpu, self.log = container, cpu, log

    def cc(self, *args):
        return [self.qcc, *build_qnx.CC, *args]

    def say(self, message):
        print(message, flush=True)
        self.log.write(message + "\n")

    def inside(self, value):
        return str(value).replace(self.work.as_posix(), "/w")

    def line(self, args):
        if args[0] == "AR":
            words = [T + "-ar", *args[1:]]
        elif args[:1 + len(build_qnx.CC)] == ["QCC", *build_qnx.CC]:
            rest = [a[4:] if a.startswith("-Wc,") else a for a in args[1 + len(build_qnx.CC):]]
            words = [T + "-gcc", *self.cpu.split(), "-I/w/open-extra/include"]
            if "-c" not in rest:   # a link: the stubs' folder before the sysroot's
                words.append("-L/w/open-extra/lib")
            words += rest
        else:
            raise SystemExit("unexpected command: %r" % (args,))
        return " ".join(shlex.quote(self.inside(w)) for w in words)

    def one(self, job):
        args, cwd = job
        line = self.line(args)
        code, output = self.container.run(line, self.inside(Path(cwd).as_posix()))
        return code == 0, line, output

    def run(self, args, cwd, quiet=False):
        ok, line, output = self.one((args, cwd))
        self.log.write("$ %s\n%s" % (line, output))
        if output.strip() and not quiet:
            print(output.rstrip(), flush=True)
        return ok

    def must(self, args, cwd, quiet=False):
        ok, line, output = self.one((args, cwd))
        self.log.write("$ %s\n%s" % (line, output))
        if not ok:
            raise SystemExit("FAILED: %s\n%s" % (line, output[-4000:]))
        return True

    def run_all(self, jobs, quiet=False):
        with ThreadPoolExecutor(max_workers=8) as pool:
            results = list(pool.map(self.one, jobs))
        for ok, line, output in results:
            self.log.write("$ %s%s\n%s" % (line, "" if ok else "   [failed]", output))
        return [ok for ok, _, _ in results]

    def must_all(self, jobs, quiet=False):
        with ThreadPoolExecutor(max_workers=8) as pool:
            results = list(pool.map(self.one, jobs))
        for ok, line, output in results:
            self.log.write("$ %s\n%s" % (line, output))
        failed = [(line, output) for ok, line, output in results if not ok]
        if failed:
            raise SystemExit("FAILED (%d of %d), the first: %s\n%s" % (len(failed), len(results), failed[0][0],
                                                                         failed[0][1][-4000:]))
        return [True] * len(results)


def decoder_sources(names):
    """Return build_qnx.DECODER sources. The split layout also requires DECODER_PARTS and DECODER_HEADERS."""
    listed = ["%s.c" % name for name in build_qnx.DECODER]
    wanted = listed + ["%s.inc" % name for name in build_qnx.DECODER_PARTS] + list(build_qnx.DECODER_HEADERS)
    missing = [name for name in wanted if name not in names]
    if missing:
        raise SystemExit("the decoder folder lacks %s of build_qnx.DECODER / DECODER_PARTS / DECODER_HEADERS (a tree "
                         "from before the split needs --layout single)" % ", ".join(missing))
    return listed


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("work", type=Path)
    parser.add_argument("--source", type=Path, default=ROOT, help="the tree whose apps/decoder is built")
    parser.add_argument("--layout", choices=("single", "split"),
                        help="single: nbt_decoder.c alone; split: build_qnx.DECODER "
                             "(default: split when --source is this repository, the default source, "
                             "and single for another tree). An explicit split checks its files before staging.")
    parser.add_argument("--yasm", help="a yasm 1.3.0 on this computer")
    parser.add_argument("--cpu", default=CPU)
    parser.add_argument("--release", type=Path, help="the release's nbt_decoder: no import beyond its ones")
    parser.add_argument("--ffmpeg-from", type=Path, help="an earlier work folder of this script: its FFmpeg libraries")
    args = parser.parse_args()
    work = args.work.resolve()
    if work.exists() and any(work.iterdir()):
        raise SystemExit("%s is not empty" % work)
    if args.yasm:
        version = subprocess.run([args.yasm, "--version"], stdout=subprocess.PIPE).stdout.decode(errors="replace")
        if not version.startswith("yasm 1.3.0"):
            raise SystemExit("%s is not yasm 1.3.0" % args.yasm)
        ffmpeg_qnx.yasm = lambda: args.yasm
    layout = args.layout
    if layout == "split":
        source = args.source.resolve() / "apps" / "decoder"
        if not source.is_dir():
            source = args.source.resolve() / "src" / "android_auto" / "decoder"
        split_files = [item for item in sorted(source.iterdir()) if item.is_file()]
        sources = decoder_sources({item.name for item in split_files})
    stage = Stage(work)
    ffmpeg_qnx.add_ffmpeg(stage)
    if layout != "split":
        source = args.source.resolve() / "apps" / "decoder"
        if not source.is_dir():   # a tree from before the new layout
            source = args.source.resolve() / "src" / "android_auto" / "decoder"
        if layout is None:
            layout = "split" if args.source.resolve() == ROOT.resolve() else "single"
            if layout == "split":
                split_files = [item for item in sorted(source.iterdir()) if item.is_file()]
                sources = decoder_sources({item.name for item in split_files})
    if layout == "split":
        for item in split_files:
            if item.suffix in (".c", ".h", ".inc"):
                stage.add("apps/decoder/" + item.name, text(item))
    else:
        sources = ["nbt_decoder.c"]
        for item in sorted(source.iterdir()):
            if item.is_file() and item.suffix in (".c", ".h"):
                stage.add("apps/decoder/" + item.name, text(item))
    contract = args.source.resolve() / "core" / "contract"
    for item in sorted(contract.glob("*.h")) if contract.is_dir() else []:
        stage.add("core/contract/" + item.name, text(item))
    print("decoder sources of %s" % source)
    (work / "out").mkdir(exist_ok=True)
    (work / "open-extra/lib").mkdir(parents=True, exist_ok=True)
    for name, content in list(EXTRA_HEADERS.items()) + list(DECODER_HEADERS.items()):
        stage.add("open-extra/include/" + name, content.encode())
    stage.add("open-extra/stub.sh", STUB_SH.encode())
    stage.add("open-extra/qnx_note.c", QNX_NOTE.encode())
    build_qnx.ROOT = work   # ffmpeg() keeps its libraries under ROOT/local: not where an SDP build would look
    (work / "local").mkdir(exist_ok=True)
    if args.ffmpeg_from:
        kept = sorted((args.ffmpeg_from.resolve() / "local").glob("ffmpeg-lib-*"))
        if len(kept) != 1:
            raise SystemExit("%s: no FFmpeg libraries there" % args.ffmpeg_from)
        shutil.copytree(kept[0], work / "local" / kept[0].name)
    container = Container(work)
    try:
        with open(work / "build.log", "w", encoding="utf-8", newline="\n") as log:
            b = Builder(work, container, args.cpu, log)
            b.say("toolchain: " + container.run(T + "-gcc --version | sed 1q")[1].strip() + ", " + args.cpu)
            for library, names in sorted(DECODER_STUBS.items()):
                code, output = container.run("sh /w/open-extra/stub.sh %s %s" % (library, " ".join(names)))
                b.say(output.strip())
                if code:
                    raise SystemExit("stub failed")
            code, output = container.run("%s-gcc -c open-extra/qnx_note.c -o open-extra/qnx_note.o" % T)
            if code:
                raise SystemExit("the QNX note did not compile: " + output)
            build_qnx.ffmpeg(b)
            w = work
            ok = b.run(b.cc("-O2", "-Wall", "-Wextra", "-Wc,-std=gnu99",
                            "-I" + (w / "ffmpeg-lib/include").as_posix(), "-I" + (w / "ffmpeg").as_posix(),
                            "-I" + w.as_posix(), *[(w / "apps/decoder" / n).as_posix() for n in sources],
                            (w / "open-extra/qnx_note.o").as_posix(),
                            (w / "ffmpeg-lib/libavcodec.a").as_posix(),
                            (w / "ffmpeg-lib/libavutil.a").as_posix(), "-lm", "-o",
                            (b.out / "nbt_decoder").as_posix()), w)
            if not ok:
                raise SystemExit("nbt_decoder did not compile (see above)")
            code, output = container.run(
                "%s-objdump -d --no-show-raw-insn out/nbt_decoder > out/nbt_decoder.dis && %s-readelf -d -l "
                "out/nbt_decoder > out/nbt_decoder.readelf && ls -l out && sha256sum out/nbt_decoder" % (T, T))
            b.say(output.strip())
            if code:
                raise SystemExit("listing failed")
            if args.release:
                sys.path.insert(0, str(Path(__file__).resolve().parent))
                from compare_with_release import Elf
                extra = sorted(Elf(str(b.out / "nbt_decoder")).imports - Elf(str(args.release)).imports)
                b.say("imports the release does not have: " + (" ".join(extra) or "none"))
                if extra:
                    raise SystemExit("nbt_decoder imports names the release does not")
            b.say("DECODER_BUILD_DONE")
    finally:
        container.stop()


if __name__ == "__main__":
    main()
