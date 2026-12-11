# SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
# build the standalone Classic plugin and its two BMW resource archives
import argparse
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
from zipfile import ZIP_DEFLATED, ZipFile

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "installer"))
from art import draw_frame  # noqa: E402
from elf_symbols import HMI_LIBS, RUNTIME_LIBS, dynamic_symbols  # noqa: E402
from layout import TEXTS  # noqa: E402

HERE = Path(__file__).resolve().parent
NAME = "BoostAndTorque"
LANGUAGES = "de en-UK en-US es-ES es-US fr-CA fr-FR it pt pl ru".split()
IMAGE_LIMIT_BYTES = 900_000


def build_library(args, target):
    env = os.environ.copy()
    host = args.sdp / "host/win32/x86"
    env.update(QNX_HOST=str(host), QNX_TARGET=str(args.sdp / "target/qnx6"))
    env["PATH"] = str(host / "usr/bin") + os.pathsep + env["PATH"]
    libs = [args.fw / name for name in HMI_LIBS]
    libs += [args.sdp / "target/qnx6/x86/lib" / name for name in RUNTIME_LIBS]
    compiler = host / "usr/bin/ntox86-g++.exe"
    subprocess.run([
        compiler, "-O2", "-Wall", "-Wextra", "-Werror", "-fPIC", "-fvisibility=hidden",
        "-fno-exceptions", "-fno-rtti", "-shared", "-nostdlib", "-Wl,-s,-z,defs",
        "-Wl,-soname," + target.name, "-I", HERE.parents[2], HERE / "page.cpp", HERE / "refresh.cpp",
        *libs, "-o", target,
    ], env=env, check=True)
    return host / "usr/bin/ntox86-nm.exe", libs


def write_symbols(library, nm, providers, output):
    result = subprocess.check_output([nm, "-D", "-u", library], text=True)
    imports = {line.split()[-1] for line in result.splitlines() if line.strip()}
    if imports != dynamic_symbols(library.read_bytes())[0]:
        raise ValueError("Undefined symbols reported by nm and ELF differ")
    exports = [(path.name, dynamic_symbols(path.read_bytes())[1]) for path in providers]
    rows = []
    for symbol in sorted(imports):
        provider = next((name for name, names in exports if symbol in names), None)
        if provider is None:
            raise ValueError("Unresolved import: " + symbol)
        rows.append(f"{provider} {symbol}\n")
    output.write_text("".join(rows), encoding="ascii")


def build_images(target):
    largest = (0, "")
    with ZipFile(target, "w", ZIP_DEFLATED) as images:
        for twentieths in range(41):
            name = f"{55000 + twentieths}.png"
            frame = draw_frame(twentieths)
            images.writestr(name, frame)
            largest = max(largest, (len(frame), name))
    size_bytes = target.stat().st_size
    print(f"{target.name}: {size_bytes:,} bytes; largest image: {largest[1]} ({largest[0]:,} bytes)")
    if size_bytes >= IMAGE_LIMIT_BYTES:
        raise ValueError(f"{target.name} exceeds {IMAGE_LIMIT_BYTES:,} bytes")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--sdp", type=Path, default=Path("C:/QNX650"))
    parser.add_argument("--fw", type=Path, required=True, help="directory with the two Classic HMI framework libraries")
    parser.add_argument("--out", type=Path, required=True, help="destination directory for the standalone zip")
    args = parser.parse_args()
    args.out.mkdir(exist_ok=True, parents=True)
    with tempfile.TemporaryDirectory(dir=args.out) as temp:
        staging = Path(temp)
        library = staging / ("lib" + NAME + ".so")
        nm, providers = build_library(args, library)
        for ext in (".xml", ".manifest"):
            shutil.copyfile(HERE / (NAME + ext), staging / (NAME + ext))
        with ZipFile(staging / (NAME + "_ALL_Texts.zip"), "w", ZIP_DEFLATED) as texts:
            entries = "".join(f"{i}={text}\n" for i, text in enumerate(TEXTS, 1))
            for language in LANGUAGES:
                texts.writestr(language + ".txt", f"100000={language}\n" + entries)
        build_images(staging / (NAME + "_ALL_Images.zip"))
        package = staging / (NAME + ".zip")
        files = sorted(staging.iterdir())
        with ZipFile(package, "w", ZIP_DEFLATED) as result:
            for source in files:
                result.write(source, NAME + "/" + source.name)
        symbols = staging / "symbols.txt"
        write_symbols(library, nm, providers, symbols)
        payload = args.out / "payload"
        payload.mkdir(exist_ok=True)
        for source in [*files, symbols]:
            source.replace(payload / source.name)
        package.replace(args.out / package.name)


if __name__ == "__main__":
    main()
