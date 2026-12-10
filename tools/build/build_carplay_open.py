"""nbt_carplay with the open QNX 6.5.0 x86 toolchain (GCC 4.4.2 from the GNU sources, no QNX SDP): prepares the work
folder and writes the compile steps for the toolchain's container.

SPDX-License-Identifier: GPL-3.0-only

  python tools/build/build_carplay_open.py <work folder> [--source <tree>] [--again]

The steps are not written by hand: tools/build/build_qnx.py's own mbedtls() and carplay() run against a recorder in place
of the SDP build, so the files, their order and their flags are the official build's. What differs is on the compiler's
command line: qcc's "-V4.4.2,gcc_ntox86" becomes the cross gcc, "-Wc,-std=gnu99" becomes "-std=gnu99", nbt_carplay's own
files get -I for the declarations the open sysroot lacks, and the link gets the stubs with the names it lacks and
-lqnxopen (popen and pclose: in the SDP they come from the static part of libc, the open sysroot has its own).
--source takes plugins/carplay from another tree (the release's commit, to compare what the toolchain makes of the same
source with the release's binary).

Then, in the container (qnx-open-host, the toolchain at /opt/qnx-open, the work folder at /w):
  sh /w/build.sh        ->  /w/out/nbt_carplay

Experimental: the sysroot's headers are hand-written and the result is not validated against an SDP build
(tools/build/compare_with_release.py says how far the machine code agrees with the release's).
"""
import argparse
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import build_qnx  # noqa: E402
from build_all import ROOT, Stage, add_mbedtls, text  # noqa: E402
from carplay_deps import add_carplay_deps  # noqa: E402

T = "i486-pc-nto-qnx6.5.0"
CPU = "-march=i386 -mtune=i386"

# What the open sysroot lacks for nbt_carplay, kept in the work folder (the toolchain itself is not changed).
# Headers: declarations as in QNX's library reference for 6.5.0; each file goes on to the sysroot's own.
EXTRA_HEADERS = {
    # In place of the sysroot's file (its whole content, with one change): the 64 bit types are aligned to 8 bytes
    # inside structures. The release's own machine code says so: its mbedtls_sha512_init clears 216 bytes (two and
    # eight uint64_t, 128 bytes and an int: 212 with the 4 byte alignment the i386 ABI gives a long long), and the
    # same shows in every structure with a 64 bit member (tools/build/compare_with_release.py).
    "_qnx_open.h": """#ifndef _QNX_OPEN_H
#define _QNX_OPEN_H
#ifdef __cplusplus
#define __BEGIN_DECLS extern "C" {
#define __END_DECLS }
#else
#define __BEGIN_DECLS
#define __END_DECLS
#endif
typedef signed char        _Int8t;
typedef unsigned char      _Uint8t;
typedef short              _Int16t;
typedef unsigned short     _Uint16t;
typedef int                _Int32t;
typedef unsigned int       _Uint32t;
typedef long long          _Int64t __attribute__((__aligned__(8)));
typedef unsigned long long _Uint64t __attribute__((__aligned__(8)));
#ifndef _SIZE_T_DEFINED_Q
#define _SIZE_T_DEFINED_Q
#endif
#endif
""",
    # errno's address does not change within a thread, and the release's code reads it once where the source names
    # errno twice (net_recv: one call, one compare): the function is declared so that the compiler may do that
    "errno.h": """#ifndef NBT_OPEN_EXTRA_ERRNO_H
#define NBT_OPEN_EXTRA_ERRNO_H
#include_next <errno.h>
extern int *__get_errno_ptr(void) __attribute__((__const__));
#endif
""",
    "sys/usbdi.h": """#ifndef NBT_OPEN_EXTRA_USBDI_H
#define NBT_OPEN_EXTRA_USBDI_H
#include_next <sys/usbdi.h>
#ifndef USBD_TIME_INFINITY
#define USBD_TIME_INFINITY 0xFFFFFFFF
#endif
usbd_configuration_descriptor_t *usbd_configuration_descriptor(struct usbd_device *, uint8_t, struct usbd_desc_node **);
char *usbd_string(struct usbd_device *, uint8_t, int);
int usbd_select_interface(struct usbd_device *, uint8_t, uint8_t);
int usbd_select_config(struct usbd_device *, uint8_t);
int usbd_setup_interrupt(struct usbd_urb *, uint32_t, void *, uint32_t);
#endif
""",
    "sys/mman.h": """#ifndef NBT_OPEN_EXTRA_MMAN_H
#define NBT_OPEN_EXTRA_MMAN_H
#include_next <sys/mman.h>
int shm_open(const char *, int, mode_t);
int shm_unlink(const char *);
#endif
""",
}
# Stubs: the sysroot's link-only library written again with these names added (two libraries of one name cannot be
# linked: the linker takes the first and skips the other). Only names that the release's nbt_carplay imports
# (tools/build/compare_with_release.py checks that), so they are in every head unit that binary runs on.
EXTRA_STUBS = {
    "libusbdi.so.2": ["usbd_configuration_descriptor", "usbd_string", "usbd_select_interface", "usbd_select_config",
                      "usbd_setup_interrupt"],
    "libc.so.3": ["shm_open"],
    "libm.so.2": ["lrintf"],
}
# The sysroot's stub as its build made it (toolchain/runtime/mkstub.py, build-sysroot.sh): empty functions, objects
# as arrays of their size, and its reference that makes an executable export a name the library itself looks up.
STUB_SH = r"""#!/bin/sh
# stub.sh <library, e.g. libc.so.3> <name>...: /w/open-extra/lib/<library> = the sysroot's stub plus these functions
set -e
PATH=/opt/qnx-open/bin:$PATH
T=i486-pc-nto-qnx6.5.0
L=/opt/qnx-open/$T/sysroot/x86/lib
so=$1; shift
base=`echo $so | sed 's/\.so\..*//'`
c=/w/open-extra/$base.c
$T-nm -D -S --defined-only $L/$so | awk '
  { name = $NF; type = $(NF-1); size = NF == 4 ? $2 : "" }
  name ~ /^(_btext|_etext|_edata|_end|__bss_start|_init|_fini)$/ { next }
  type ~ /^[TtWw]$/ && name ~ /^__ref_/ { x = substr(name, 7); print "extern int " x "; void *" name "(void) { return &" x "; }"; next }
  type ~ /^[TtWw]$/ { print "void " name "(void) {}"; next }
  type ~ /^[BbDdRrCc]$/ && size != "" { printf "char %s[0x%s] __attribute__((aligned(4)));\n", name, size; next }
  { print "#error unexpected symbol " $0 }' > $c
for s in "$@"; do
  if grep -q "^void $s(void)" $c; then echo "stub.sh: $s is already in the sysroot's $so"; exit 1; fi
  echo "void $s(void) {}" >> $c
done
$T-gcc -O0 -fPIC -fno-builtin -w -c $c -o /w/open-extra/$base.o
$T-ld -shared -soname $so -o /w/open-extra/lib/$so /w/open-extra/$base.o
ln -sf $so /w/open-extra/lib/$base.so
echo "stub $so: `grep -c . $c` names, $# added"
"""
# every line of a steps file is one compile; a failed one leaves /w/failed and its output in the log
PARALLEL = ("tr '\\n' '\\0' < /w/%s | xargs -0 -P ${JOBS:-8} -n 1 sh -c 'eval \"$0\" || { echo \"FAILED: $0\"; "
            "touch /w/failed; }' > /w/%s.log 2>&1")


class Recorder:
    """What build_qnx's steps need of its Builder; every command is kept instead of run."""

    def __init__(self, work):
        self.work = work
        self.out = work / "out"
        self.qcc, self.ar = "QCC", "AR"
        self.groups = []   # (parallel, [(command, folder)])

    def cc(self, *args):
        return [self.qcc, *build_qnx.CC, *args]

    def say(self, message):
        print(message)

    def run(self, args, cwd, quiet=False):
        self.groups.append((False, [(args, cwd)]))
        return True

    must = run

    def run_all(self, jobs, quiet=False):
        self.groups.append((True, list(jobs)))
        return [True] * len(jobs)

    must_all = run_all


def shell(args, cwd, work):
    """One recorded command as a line for the container's shell."""
    if args[0] == "AR":
        words = [T + "-ar", *args[1:]]
    elif args[:2] == ["QCC", *build_qnx.CC]:
        words = [T + "-gcc", "$CPU"] + ["-std=gnu99" if a == "-Wc,-std=gnu99" else a for a in args[2:]]
        if "-c" in words:
            words.insert(2, "-I/w/open-extra/include")
        if "-lusbdi" in words:   # the link
            # the objects as they are when the link runs (the recorder ran before any existed), in the same order;
            # the stubs' folder before the sysroot's, for -lusbdi, -lm and gcc's own -lc
            words = [w for w in words if not w.startswith("carplay-obj/")]
            words[2:2] = ["carplay-obj/*.o", "-L/w/open-extra/lib"]
            words.append("-lqnxopen")
    else:
        raise SystemExit("unexpected command: %r" % (args,))
    line = "cd %s && %s" % (Path(cwd).as_posix(), " ".join("'%s'" % w if any(c in w for c in ' "=') else w
                                                           for w in words))
    return line.replace(work.as_posix(), "/w")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("work", type=Path)
    parser.add_argument("--source", type=Path, default=ROOT, help="the tree whose plugins/carplay is built")
    parser.add_argument("--again", action="store_true", help="write into a work folder that is already there")
    args = parser.parse_args()
    work = args.work.resolve()
    if work.exists() and any(work.iterdir()) and not args.again:
        raise SystemExit("%s is not empty" % work)
    stage = Stage(work)
    add_mbedtls(stage)
    add_carplay_deps(stage)
    source = args.source.resolve() / "plugins" / "carplay"
    if not source.is_dir():   # a tree from before the new layout
        source = args.source.resolve() / "src" / "carplay"
    count = 0
    for item in sorted(source.rglob("*")):
        if item.is_file() and item.suffix in (".c", ".h"):
            stage.add("plugins/carplay/" + item.relative_to(source).as_posix(), text(item))
            count += 1
    contract = args.source.resolve() / "core" / "contract"
    for item in sorted(contract.glob("*.h")) if contract.is_dir() else []:
        stage.add("core/contract/" + item.name, text(item))
    print("%d files of %s" % (count, source))
    (work / "out").mkdir(exist_ok=True)
    (work / "open-extra/lib").mkdir(parents=True, exist_ok=True)
    for name, content in EXTRA_HEADERS.items():
        stage.add("open-extra/include/" + name, content.encode())
    stage.add("open-extra/stub.sh", STUB_SH.encode())
    recorder = Recorder(work)
    build_qnx.mbedtls(recorder)
    tlsinc = ["-I" + (work / "mbedtls-3.6.7/include").as_posix()]
    tlslibs = [(work / "mbedtls-3.6.7/library" / n).as_posix() for n in ("libmbedtls.a", "libmbedx509.a",
                                                                         "libmbedcrypto.a")]
    build_qnx.carplay(recorder, tlsinc, tlslibs)
    lines = ["#!/bin/sh", "# written by tools/build/build_carplay_open.py: the steps of tools/build/build_qnx.py for nbt_carplay",
             "PATH=/opt/qnx-open/bin:$PATH", "LC_ALL=C; export LC_ALL", "set -e", "rm -f /w/failed",
             'CPU="${CPU:-%s}"; export CPU' % CPU]
    for name, symbols in sorted(EXTRA_STUBS.items()):
        lines.append("sh /w/open-extra/stub.sh %s %s" % (name, " ".join(symbols)))
    steps = 0
    for number, (parallel, jobs) in enumerate(recorder.groups):
        commands = [shell(command, cwd, work) for command, cwd in jobs]
        steps += len(commands)
        if parallel:
            name = "steps-%d.txt" % number
            (work / name).write_bytes(("\n".join(commands) + "\n").encode())
            lines.append(PARALLEL % (name, name))
            lines.append("if test -e /w/failed; then grep -B 12 FAILED /w/%s.log | sed 60q; exit 1; fi" % name)
            lines.append("echo '%d compiled (%s)'" % (len(commands), name))
        else:
            lines += commands
    lines += ["ls -l /w/out", "echo CARPLAY_BUILD_DONE"]
    (work / "build.sh").write_bytes(("\n".join(lines) + "\n").encode())
    print("%d steps in %s/build.sh" % (steps, work))


if __name__ == "__main__":
    main()
