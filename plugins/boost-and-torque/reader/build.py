# SPDX-License-Identifier: GPL-3.0-only
# build the QNX boost reader and check its imports against the car's libraries
import argparse
import os
from pathlib import Path
import subprocess
import sys

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
sys.dont_write_bytecode = True
sys.path.insert(0, str(ROOT / "tools/build"))
import build_qnx as qnx


def undefined(path):
    command = [qnx.tool("ntox86-nm"), "-D", "-u", str(path)]
    rows = (line.split() for line in subprocess.check_output(command, text=True).splitlines())
    return {fields[1]: fields[0] for fields in rows if len(fields) == 2 and fields[0] in {"U", "w", "v"}}


def readelf(path, *flags):
    command = [qnx.tool("ntox86-readelf"), *flags, str(path)]
    result = subprocess.run(command, capture_output=True, text=True, check=True)
    for line in result.stderr.splitlines():
        # The boot libc has PT_DYNAMIC and no .dynamic section header.
        if line != "readelf: Error: no .dynamic section in the dynamic segment":
            print(line, file=sys.stderr)
    return result.stdout


def exports(path):
    rows = (line.split() for line in readelf(path, "-D", "-s", "-W").splitlines())
    names = {f[8] for f in rows if len(f) == 9 and f[0].isdigit() and f[5] in {"GLOBAL", "WEAK"}
             and f[6] in {"DEFAULT", "PROTECTED"} and f[7] != "UND"}
    if not names:
        raise SystemExit(f"No dynamic export definitions found in {path}")
    return names


def copy_relocations(path):
    rows = (line.split() for line in readelf(path, "-r", "-W").splitlines())
    return {f[4] for f in rows if len(f) >= 5 and f[2] == "R_386_COPY"}


def audit_entries(report, entries, baseline, libraries):
    unresolved = []
    for name in sorted(entries):
        providers = [lib for lib, names in libraries.items() if name in names]
        origin = "shared" if name in baseline else "new"
        strength = "weak" if entries[name] in {"w", "v"} else "required"
        report.write(f"{name} {origin} {strength} {', '.join(providers) or 'UNRESOLVED'}\n")
        if not providers:
            unresolved.append((name, origin, strength))
    for name in sorted(baseline - entries.keys()):
        report.write(f"{name} cluster-only\n")
    return unresolved


def audit(imports, binary, cluster, car, out):
    baseline = undefined(cluster)
    libraries = [car / path for path in ("boot/lib/libc.so.3", "lib/libm.so.2", "lib/libcpp.so.4")]
    definitions = {path.name: exports(path) for path in libraries}
    with (out / "imports-audit.txt").open("w", encoding="ascii") as report:
        report.write("Undefined dynamic symbols\n")
        unresolved = audit_entries(report, imports, baseline.keys(), definitions)
        report.write("\nCopy relocations\n")
        relocations = dict.fromkeys(copy_relocations(binary), "U")
        unresolved += audit_entries(report, relocations, copy_relocations(cluster), definitions)
    new = imports.keys() - baseline.keys()
    print(f"{len(imports)} imports, {len(imports) - len(new)} shared, {len(new)} new, "
          f"{len(baseline.keys() - imports.keys())} cluster-only")
    print("New imports: " + ", ".join(sorted(new)))
    for name, origin, strength in unresolved:
        print(f"Unresolved {origin} {strength}: {name}")
    missing = [name for name, origin, strength in unresolved if strength == "required" or origin == "new"]
    if missing:
        raise SystemExit("Missing from car libraries: " + ", ".join(missing))
    print(f"All required imports and {len(relocations)} copy relocations have providers")


def main():
    parser = argparse.ArgumentParser(description="Build the standalone QNX nbt_boost reader")
    parser.add_argument("--out", type=Path, default=ROOT / "build/boost-and-torque/reader")
    parser.add_argument("--cluster", type=Path, help="repository-built nbt_cluster for the import audit")
    parser.add_argument("--car-libs", type=Path, help="root of the extracted QNX filesystem for the import audit")
    args = parser.parse_args()
    if bool(args.cluster) != bool(args.car_libs):
        parser.error("--cluster and --car-libs must be supplied together")
    out = args.out.resolve()
    if ROOT / "build" not in out.parents:
        parser.error("--out must be under build/ in the repository")
    out.mkdir(parents=True, exist_ok=True)
    qnx.use_toolchain()
    for name in ("TMP", "TEMP", "TMPDIR"):
        os.environ[name] = str(out)
    most = ROOT / "platform/most-dsi"
    binary = out / "nbt_boost"
    command = [qnx.tool("qcc"), *qnx.CXX, "-I" + most.as_posix(), "-I" + ROOT.as_posix(),
               "nbt_boost.cpp", "transport.cpp", "transport_events.cpp", (most / "dsi_client.cpp").as_posix(),
               (most / "most/client.cpp").as_posix(), "-o", binary.as_posix(), "-lm"]
    subprocess.run(command, cwd=HERE, check=True)
    imports = undefined(binary)
    (out / "symbols.txt").write_text("".join(name + "\n" for name in sorted(imports)), encoding="ascii")
    print(f"Built {binary} ({binary.stat().st_size} bytes)")
    print(f"Wrote {len(imports)} undefined dynamic symbols to {out / 'symbols.txt'}")
    if args.cluster:
        audit(imports, binary, args.cluster, args.car_libs, out)


if __name__ == "__main__":
    main()
