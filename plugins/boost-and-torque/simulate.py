# SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
# publish moving boost and torque samples to a PC simulation directory
import argparse
import math
from pathlib import Path
import re
import time

PERIOD_S = 0.15
WANT_LIMIT_MS = 2000
AMBIENT_INTERVAL_MS = 10000
RAW_AMBIENT = 0x6400


def monotonic_ms():
    return time.monotonic_ns() // 1_000_000


def read_want(path):
    try:
        with path.open("rb") as stream:
            data = stream.read(32)
    except OSError:
        return None
    if len(data) >= 32:
        return None
    fields = re.fullmatch(rb"([0-9]+) ([0-9]+)\n", data)
    if fields:
        stamp, period_ms = map(int, fields.groups())
        if stamp < 2**63 and 100 <= period_ms <= 1000:
            return stamp, period_ms
    return None


def publish(path, record):
    staging = path.with_name(path.name + ".new")
    staging.write_bytes((record + "\n").encode("ascii"))
    staging.replace(path)


def simulate(directory, follow_want):
    want = directory / "nbt-boost-and-torque-want"
    torque = directory / "nbt-aa-torque"
    boost = directory / "nbt-aa-boost-v2"
    previous_want = read_want(want)
    want_seen_ms = ambient_ms = None
    visible = False
    started_ms = monotonic_ms()
    seq = 0
    while True:
        lease = read_want(want)
        stamp, period_ms = lease or (None, None)
        local_ms = monotonic_ms()
        if lease != previous_want:
            want_seen_ms = local_ms if lease is not None else None
            previous_want = lease
        fresh = stamp is not None and 0 <= local_ms - stamp < WANT_LIMIT_MS
        now_ms = local_ms
        if follow_want:
            fresh = want_seen_ms is not None and local_ms - want_seen_ms < WANT_LIMIT_MS
            now_ms = stamp + local_ms - want_seen_ms if fresh else None
        if fresh != visible:
            print("want active" if fresh else "want inactive", flush=True)
            visible = fresh
        if now_ms is not None:
            if ambient_ms is None or now_ms < ambient_ms or now_ms - ambient_ms >= AMBIENT_INTERVAL_MS:
                ambient_ms = now_ms
            seconds = (local_ms - started_ms) / 1000
            boost_mbar = round(730 + 1320 * math.sin(seconds * 0.78))
            torque_nm = round(290 + 385 * math.sin(seconds * 0.53 - 0.7))
            raw_live = round((RAW_AMBIENT + boost_mbar * 256 / 10) / 2)
            publish(torque, f"{seq} {now_ms} {torque_nm}")
            publish(boost, f"{seq} {now_ms} {raw_live} {ambient_ms} {RAW_AMBIENT}")
            seq = (seq + 1) % (2**32)
        time.sleep(period_ms / 1000 if fresh else PERIOD_S)


def main():
    parser = argparse.ArgumentParser(description="Publish simulated page data in a local RAM directory.")
    parser.add_argument("ram_directory", type=Path, help="existing local directory shared with the page")
    parser.add_argument("--follow-want", action="store_true", help="derive guest time from changing want records")
    args = parser.parse_args()
    if not args.ram_directory.is_dir():
        parser.error("ram_directory must be an existing directory")
    try:
        simulate(args.ram_directory, args.follow_want)
    except KeyboardInterrupt:
        pass


if __name__ == "__main__":
    main()
