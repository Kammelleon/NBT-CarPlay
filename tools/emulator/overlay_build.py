# SPDX-License-Identifier: GPL-3.0-only
# build the emulator's GL bridge with the stability notice overlay

# Copyright (C) 2026 Valentin Radu

import importlib.util
import shutil
import struct
import subprocess
import urllib.request
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
BRIDGE = "work/bridge-v2"
ZIG = "work/graphics-port/toolchain/zig-x86_64-windows-0.15.2/zig.exe"
ANGLE_BIN = "work/graphics-port/host/angle/angle-x64/bin"
KHRONOS = {"EGL/egl.h": "EGL-Registry/main/api/EGL/egl.h",
           "EGL/eglplatform.h": "EGL-Registry/main/api/EGL/eglplatform.h",
           "KHR/khrplatform.h": "EGL-Registry/main/api/KHR/khrplatform.h",
           "GLES2/gl2.h": "OpenGL-Registry/main/api/GLES2/gl2.h",
           "GLES2/gl2platform.h": "OpenGL-Registry/main/api/GLES2/gl2platform.h"}


def replace_once(text, old, new, name):
    """Hook into a copy of the emulator's sources: old must occur exactly once (its line ends as the file's)."""
    if "\r\n" in text:
        old, new = old.replace("\n", "\r\n"), new.replace("\n", "\r\n")
    if text.count(old) != 1:
        raise SystemExit("emulator: %s: hook point found %d times (emulator sources changed?)"
                         % (name, text.count(old)))
    return text.replace(old, new)


def hook(path, *pairs):
    text = path.read_bytes().decode("utf-8")
    for old, new in pairs:
        text = replace_once(text, old, new, path.name)
    path.write_bytes(text.encode("utf-8"))


def pe_exports(path):
    """The names a Windows DLL exports (its export directory)."""
    d = path.read_bytes()
    pe = struct.unpack_from("<I", d, 0x3c)[0]
    sections, optional_size = struct.unpack_from("<H", d, pe + 6)[0], struct.unpack_from("<H", d, pe + 20)[0]
    optional = pe + 24
    directories = optional + (112 if struct.unpack_from("<H", d, optional)[0] == 0x20b else 96)
    table = []
    for i in range(sections):
        size, address, raw_size, raw = struct.unpack_from("<IIII", d, optional + optional_size + 40 * i + 8)
        table.append((address, max(size, raw_size), raw))

    def offset(rva):
        return next(raw + rva - address for address, size, raw in table if address <= rva < address + size)

    directory = offset(struct.unpack_from("<I", d, directories)[0])
    count, names = struct.unpack_from("<I", d, directory + 24)[0], struct.unpack_from("<I", d, directory + 32)[0]
    result = []
    for i in range(count):
        start = offset(struct.unpack_from("<I", d, offset(names) + 4 * i)[0])
        result.append(d[start:d.index(b"\0", start)].decode("ascii"))
    return result


def angle(emulator, folder):
    """ANGLE's import libraries (from the emulator's DLLs) and the Khronos headers, made once; returns include, libs."""
    zig = emulator / ZIG
    lib, include = folder / "lib", folder / "include"
    lib.mkdir(parents=True, exist_ok=True)
    libs = []
    for name in ("libEGL", "libGLESv2"):
        implib = lib / (name + ".dll.lib")
        if not implib.is_file():
            definition = lib / (name + ".def")
            names = pe_exports(emulator / ANGLE_BIN / (name + ".dll"))
            definition.write_text("LIBRARY %s.dll\nEXPORTS\n" % name + "".join("  %s\n" % n for n in names))
            subprocess.run([str(zig), "dlltool", "-d", str(definition), "-l", str(implib), "-m", "i386:x86-64"],
                           check=True)
        libs.append(implib)
    for header, source in KHRONOS.items():
        target = include / header
        if not target.is_file():
            target.parent.mkdir(parents=True, exist_ok=True)
            with urllib.request.urlopen("https://raw.githubusercontent.com/KhronosGroup/" + source, timeout=60) as r:
                target.write_bytes(r.read())
    return include, libs


def build_overlay(emulator, folder):
    """Build the guest GL library and host renderer with the overlay."""
    spec = importlib.util.spec_from_file_location("nbt_emulator_bridge_build", emulator / BRIDGE / "build.py")
    bridge = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(bridge)
    zig = str(emulator / ZIG)
    guest, host = folder / "guest", folder / "host"
    for part, target in (("guest", guest), ("host", host)):
        shutil.rmtree(target, ignore_errors=True)
        target.mkdir(parents=True)
        for source in (emulator / BRIDGE / part).iterdir():
            if source.suffix in (".c", ".h"):
                shutil.copy2(source, target / source.name)
        shutil.copy2(ROOT / ("tools/emulator/overlay_%s.c" % part), target / ("overlay_%s.c" % part))
    hook(guest / "egl.c", ("NBT_API EGLBoolean eglSwapBuffers(EGLDisplay dpy, EGLSurface surf)\n{\n",
                           "NBT_API EGLBoolean eglSwapBuffers(EGLDisplay dpy, EGLSurface surf)\n{\n"
                           "    { extern void nbt_overlay_start(void); nbt_overlay_start(); }   "
                           "/* overlay_guest.c */\n"))
    hook(host / "glh.h", ("#endif", "/* tools/emulator/overlay_host.c */\n"
                                    "int glh_overlay_validate(const uint8_t *p, uint32_t len);\n"
                                    "void glh_overlay_frame(uint8_t **pixels, int w, int h, const char *path);\n"
                                    "void glh_overlay_record(const uint8_t *p, uint32_t len, const char *path);\n"
                                    "\n#endif"))
    hook(host / "validate.c", ("    case 144: return L == 28;\n",
                               "    case 144: return L == 28;\n    case 200: return glh_overlay_validate(p, L);\n"))
    hook(host / "render.c",
         ("if (main_target) glh_publish_async(&R.readback, R.w, R.h, R.frame_path);",
          "if (main_target) glh_overlay_frame(&R.readback, R.w, R.h, R.frame_path);"),
         ("    case 6: glFinish(); return RUN_ON;\n",
          "    case 6: glFinish(); return RUN_ON;\n    case 200: glh_overlay_record(p, L, R.frame_path); "
          "return RUN_ON;\n"))
    lib = guest / "libnbtgl.so"
    subprocess.run([zig, "cc", *bridge.GUEST_FLAGS, "-o", str(lib), "-I", str(ROOT),
                    *[str(guest / s) for s in bridge.GUEST_SOURCES + ["overlay_guest.c"]]], check=True)
    include, libs = angle(emulator, folder.parent / "angle")
    renderer = host / "nbt-glhost-v2.exe"
    subprocess.run([zig, "cc", *bridge.HOST_FLAGS, "-o", str(renderer),
                    *[str(host / s) for s in bridge.HOST_SOURCES + ["overlay_host.c"]],
                    "-I", str(include), *[str(p) for p in libs], "-lws2_32", "-lkernel32", "-luser32"], check=True)
    return lib, renderer
