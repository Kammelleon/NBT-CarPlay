"""Keeps the code rules from getting worse while the old code is being cut down.

SPDX-License-Identifier: GPL-3.0-only

  python tools/check/ratchet.py            fail when a file has more problems than tools/check/baseline.txt allows
  python tools/check/ratchet.py --update   write the current counts into the baseline

A file that is not in the baseline must have no problems at all. Lower the baseline with --update whenever a file got
better, so it cannot slip back.
"""
import sys
from collections import Counter
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import check_rules  # noqa: E402

BASELINE = Path(__file__).resolve().parent / "baseline.txt"


def current():
    files = [p for layer in check_rules.LAYERS for p in sorted((check_rules.ROOT / layer).rglob("*"))
             if p.suffix in check_rules.SOURCES]
    counts = Counter()
    for path in files:
        for problem in check_rules.check_file(path):
            counts[problem.split(":", 1)[0]] += 1
    return counts


def read_baseline():
    if not BASELINE.exists():
        return {}
    pairs = (line.split(None, 1) for line in BASELINE.read_text().splitlines() if line.strip())
    return {path.strip(): int(count) for count, path in pairs}


def main(args):
    counts = current()
    if args == ["--update"]:
        BASELINE.write_text("".join("%5d %s\n" % (counts[p], p) for p in sorted(counts)))
        print("baseline: %d files, %d problems" % (len(counts), sum(counts.values())))
        return 0
    allowed = read_baseline()
    worse = sorted(p for p in counts if counts[p] > allowed.get(p, 0))
    better = sorted(p for p in allowed if counts.get(p, 0) < allowed[p])
    for path in worse:
        print("worse: %s has %d problems, %d allowed (python tools/check/check_rules.py %s)"
              % (path, counts[path], allowed.get(path, 0), path))
    if better:
        print("%d files got better: run python tools/check/ratchet.py --update" % len(better))
    print("rules: %d problems in %d files, baseline %d" % (sum(counts.values()), len(counts), sum(allowed.values())))
    return 1 if worse else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
