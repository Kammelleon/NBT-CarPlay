"""Cases for check_rules.py: a clean tree passes and every broken rule is reported.

SPDX-License-Identifier: GPL-3.0-only

  python tools/check/test_check_rules.py
"""
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import check_rules  # noqa: E402

CLEAN = {
    "core/base/base.h": "// SPDX-License-Identifier: GPL-3.0-only\n// time and logging\nlong now_ms(void);\n",
    "core/video/window/window.h": "// SPDX-License-Identifier: GPL-3.0-only\n// the video window\n"
                                  '#include "core/base/base.h"\n#include "platform/wal/wal.h"\n',
    "core/video/window/policy.c": '#include "core/video/window/window.h"\n#include "core/video/window/rect.h"\n'
                                  "// QNX printf drops non-ASCII bytes from the format string\n"
                                  "static int paused;  // under lock\nint f(void)\n{\n    return paused;\n}\n",
    "plugins/carplay/usb/usb.c": '#include "core/video/window/window.h"\n#include "core/contract/ram3_screen.h"\n'
                                 "struct s {\n    int a;\n};\n",
    "core/contract/ram3_x.h": '// SPDX-License-Identifier: GPL-3.0-only\n// state files\n#define RAM3_X "/fs/ram3/x"\n',
    "core/video/window/flag.c": '#include "core/contract/ram3_x.h"\nint y = sizeof(RAM3_X);  // "/fs/ram3/y"\n'
                                '/* and "/fs/ram3/z"\n   over two lines */\nint z;\n',
    "platform/most-dsi/most/client.cpp": "// --- foreign code keeps its shape (2026-11-06) ---\n" * 3,
    "apps/knob/knob.hpp": '#include "platform/most-dsi/most/client.hpp"\n',
    "apps/cluster/part_x.inc": "// SPDX-License-Identifier: GPL-3.0-only\n// part of x.cpp's translation unit\n\n"
                               "namespace {\nint f()\n{\n    return 1;\n}\n}  // namespace\n",
    "apps/reset/system.c": "#include <time.h>\n#include <mbedtls/ssl.h>  // TLS\n#include <stdio.h> /* io */\n",
    "apps/reset/hidden.c": '/* old: \n#include "core/base/clock.h" */\nint x;\n',
    "plugins/carplay/launch/x.c": '#include "core/supervisor/child.h"\n',
    "plugins/carplay/launch/y.c": '#include "core/base/clock.h"\n',
    "apps/supervisor/x.c": '#include "plugins/carplay/launch/carplay_session.h"\n',
    "apps/supervisor/y.c": '#include "core/supervisor/status.h"\n',
    "apps/knob/x.cpp": '#include "plugins/carplay/knob/tel.hpp"\n',
    "plugins/carplay/knob/x.cpp": '#include "core/knob/knob.hpp"\n',
    "apps/knob/y.cpp": '#include "core/knob/bluetooth.hpp"\n',
}

BROKEN = {
    "core/base/x.c": ('#include "base.h"\n', "include without the full path"),
    "platform/wal/x.c": ('#include "core/base/base.h"\n', "include goes up a layer"),
    "plugins/carplay/cross_plugin.c": ('#include "plugins/android-auto/usb/usb.h"\n',
                                      "a plugin includes another plugin"),
    "plugins/boost-and-torque/x.c": ('#include "core/video/window/rect.h"\n', "private header of another module"),
    "core/audio/source/x.c": ('#include "core/video/window/window.h"\n', "core module includes another"),
    "core/a/long.c": ("int x;\n" * 151, "file of 151 lines"),
    "core/a/wide.c": ("int " + "x" * 120 + ";\n", "line of 125 columns"),
    "core/a/func.c": ("void f(void)\n{\n" + "    g();\n" * 49 + "}\n", "function of 51 lines"),
    "core/a/block.c": ("// one\n// two\n// three\nint x;\n", "comment longer than 2 lines"),
    "core/a/date.c": ("int x;  // since 2026-12-08\n", "date in a comment"),
    "core/a/car.c": ("// car-tested on the F11\nint x;\n", "test or request record"),
    "core/a/model.c": ("// accepted by iOS 27 on the F07\nint x;\n", "car a change was tried on"),
    "core/a/user.c": ("int x;  // (user 2026-11-06) wanted\n", "test or request record"),
    "core/a/history.c": ("// previously in nbt_knob\nint x;\n", "history in a comment"),
    "core/a/banner.c": ("// --- volume ---\nint x;\n", "decoration in a comment"),
    "core/a/arrow.c": ("// turn -> rotary\nint x;\n", "decoration in a comment"),
    "core/a/filler.c": ("// simply ensure it is closed\nint x;\n", "filler word"),
    "core/a/todo.c": ("// TODO split\nint x;\n", "TODO without an issue number"),
    "core/a/ram3.c": ('int x = open("/fs/ram3/nbt-aa-hidden", 0);\n', "/fs/ram3 path outside core/contract"),
    "core/a/retell.c": ("/* this function opens the pipe */\nint x;\n", "comment retells the code"),
    "apps/reset/x.c": ('#include "plugins/android-auto/launch/android_usb.h"\n', "private header of another module"),
    "apps/reset/base.c": ('#include "core/base/clock.h"\n', "GPL program includes PolyForm core/base"),
    "apps/reset/y.c": ('#include "core/supervisor/child.h"\n', "GPL program includes PolyForm core/supervisor"),
    "apps/reset/z.c": ('#include "core/knob/knob.hpp"\n',
                      "GPL program depends on PolyForm nbt_knob code in core/knob: core/knob/knob.hpp"),
    "apps/reset/k.c": ('#include "core/knob/kombi_list.hpp"\n',
                      "GPL program depends on PolyForm nbt_knob code in core/knob: core/knob/kombi_list.hpp"),
    "apps/knob/z.cpp": ('#include "core/knob_extra/x.h"\n', "private header of another module"),
    "apps/cluster/x.cpp": ('#include "plugins/carplay/knob/tel.hpp"\n', "private header of another module"),
    "apps/cluster/y.cpp": ('#include "plugins/carplay/knob/tel.hpp"\n',
                          "GPL program includes PolyForm plugins/carplay/knob"),
    "plugins/carplay/x.c": ('#include "core/supervisor/child.h"\n', "GPL program includes PolyForm core/supervisor"),
    "apps/reset/angle.c": ("#include <core/base/clock.h>\n", "GPL program includes PolyForm core/base"),
    "apps/reset/nospace.c": ('#include"core/base/clock.h"\n', "write includes as"),
    "apps/reset/dots.c": ('#include "core/contract/../base/clock.h"\n', "GPL program includes PolyForm core/base"),
    "apps/reset/up.c": ('#include "core/base/../contract/ram3_audio.h"\n', "include with a .. in its path"),
    "apps/reset/parent.c": ("#include <../../core/base/clock.h>\n", "include with a .. in its path"),
    "apps/reset/upper.c": ("#include <Core/base/clock.h>\n", "layer paths are written in lower case"),
    "apps/reset/upper2.c": ('#include "Core/base/clock.h"\n', "layer paths are written in lower case"),
    "apps/reset/gap.c": ('#include/**/"core/base/clock.h"\n', "write includes as"),
    "apps/reset/cont.c": ('#include \\\n"core/base/clock.h"\n', "write includes as"),
    "apps/reset/dot.c": ("#include <./Core/base/clock.h>\n", "layer paths are written in lower case"),
    "apps/reset/junk.c": ("#include <time.h> /* ok */ junk\n", "write includes as"),
    "apps/reset/bom.c": ('\ufeff#include "core/base/clock.h"\n', "GPL program includes PolyForm core/base"),
    "apps/reset/macro.c": ("#define HEADER <core/base/clock.h>\n#include HEADER\n", "write includes as"),
}


def run(files):
    with tempfile.TemporaryDirectory() as root:
        check_rules.ROOT = Path(root).resolve()
        for name, text in files.items():
            path = check_rules.ROOT / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(text, encoding="utf-8")
        return {name: check_rules.check_file(check_rules.ROOT / name) for name in files}


def found_by_folder_walk():
    """A .inc part under a scanned folder is checked like any other source."""
    with tempfile.TemporaryDirectory() as root:
        check_rules.ROOT = Path(root).resolve()
        part = check_rules.ROOT / "apps/reset/part.inc"
        part.parent.mkdir(parents=True)
        part.write_text('#include "core/base/clock.h"\n')
        problems = [p for f in check_rules.source_files([check_rules.ROOT / "apps"]) for p in check_rules.check_file(f)]
    return any("apps/reset/part.inc:1: GPL program includes PolyForm core/base" in p for p in problems)


def main():
    failed = 0
    if not found_by_folder_walk():
        failed += 1
        print("FAIL folder walk: apps/reset/part.inc not checked")
    for name, problems in run(CLEAN).items():
        if problems:
            failed += 1
            print("FAIL clean %s: %s" % (name, problems))
    for name, problems in run({n: t for n, (t, _) in BROKEN.items()}).items():
        wanted = BROKEN[name][1]
        if not any(wanted in p for p in problems):
            failed += 1
            print("FAIL %s: wanted '%s', got %s" % (name, wanted, problems))
    print("%d cases, %d failed" % (len(CLEAN) + len(BROKEN) + 1, failed))
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
