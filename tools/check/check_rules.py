"""Checks the rules of docs/CODE-RULES.md that a script can see.

SPDX-License-Identifier: GPL-3.0-only

  python tools/check/check_rules.py [FILE or FOLDER ...]

Without arguments it checks apps/, plugins/, core/ and platform/. Exit code 1 when any rule is broken.
"""
import posixpath
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
LAYERS = ["apps", "plugins", "core", "platform"]
FOREIGN = ["platform/most-dsi/", "plugins/android-auto/session/", "third_party/"]
SHARED_CORE = ["core/base", "core/contract"]
# GPL-3.0-only programs; core/base/ is PolyForm-Noncommercial-1.0.0 (core/base/README.md)
GPL_PROGRAMS = ["apps/decoder/", "plugins/carplay/", "apps/reset/", "apps/hmi-loader/", "apps/cluster/"]
SOURCES = {".c", ".h", ".cpp", ".hpp", ".inc"}
LIMITS = {"file": 150, "function": 50, "line": 120, "comment": 2}
BANNED = [
    (re.compile(r"\b20\d\d-\d\d(-\d\d)?\b"), "date in a comment"),
    (re.compile(r"car[- ]?(tested|proven|test)|tested on|not tested|user asked|\(user\b|\(car\b", re.I),
     "test or request record in a comment"),
    (re.compile(r"\bon (the|my|a|an) [EFG]\d\d\b|\b(F|E|G)\d\d (car|test|log)\b"), "car a change was tried on"),
    (re.compile(r"\b(previously|was moved|moved from|used to be)\b", re.I), "history in a comment"),
    (re.compile(r"[-=*#]{3,}|->|=>|\bNote:", re.I), "decoration in a comment"),
    (re.compile(r"\b(simply|just|safely|properly|robust|ensures?|make sure)\b", re.I), "filler word in a comment"),
    (re.compile(r"\bTODO\b(?!\s*\(?#\d+)"), "TODO without an issue number"),
    (re.compile(r"\b(this function|here we)\b", re.I), "comment retells the code"),
]
STRINGS = re.compile(r'"(?:\\.|[^"\\])*"|\'(?:\\.|[^\'\\])*\'')
INCLUDE = re.compile(r'^\s*#\s*include\s+(?:"([^"]+)"|<([^>]+)>)')
DIRECTIVE = re.compile(r"^\s*#\s*include\b")
OPENS_SCOPE = re.compile(r"^\s*(namespace\b|extern\s+\"C\")")
OPENS_TYPE = re.compile(r"^\s*(typedef\s+)?(struct|class|enum|union)\b|=\s*\{?\s*$")


def layer_of(rel):
    parts = rel.split("/")
    return parts[0] if parts[0] in LAYERS else None


def module_of(rel):
    parts = rel.split("/")
    return "/".join(parts[:-1])


def without_comments(line, in_block):
    """The line with its comments blanked, and whether a block comment is still open at its end."""
    code, at, quote = [], 0, None
    while at < len(line):
        two = line[at:at + 2]
        if in_block:
            in_block, at = (False, at + 2) if two == "*/" else (True, at + 1)
            code.append(" ")
            continue
        if quote:
            code.append(line[at:at + 2] if two[0] == "\\" else line[at])
            quote = None if line[at] == quote else quote
            at += 2 if two[0] == "\\" else 1
        elif two == "//":
            break
        elif two == "/*":
            in_block, at = True, at + 2
            code.append(" ")
        else:
            quote = line[at] if line[at] in "\"'" else None
            code.append(line[at])
            at += 1
    return "".join(code), in_block


def include_lines(lines):
    """Yields (line number, target or None) for every include directive outside a comment; None = a spelling the
    check cannot classify."""
    in_block, continued = False, False
    for n, line in enumerate(lines, 1):
        code, in_block_after = without_comments(line, in_block)
        if DIRECTIVE.match(code) or (continued and DIRECTIVE.match(line)):
            match = None if in_block or continued else INCLUDE.match(line)
            if match and without_comments(line[match.end():], False)[0].strip():
                match = None
            yield n, (match.group(1) or match.group(2), bool(match.group(1))) if match else None
        in_block, continued = in_block_after, line.endswith("\\")


def check_include_spelling(rel, found, report):
    if found is None:
        return report('write includes as #include "path" or #include <path>')
    target, quoted = found
    if ".." in target.split("/"):
        report("include with a .. in its path: %s" % target)
    first = posixpath.normpath(target).split("/")[0]
    if first.lower() in LAYERS and first not in LAYERS:
        report("layer paths are written in lower case: %s" % target)
    target = posixpath.normpath(target)
    if layer_of(rel) and (quoted or layer_of(target)):
        check_include(rel, target, report)


def check_include(rel, target, report):
    if "/" not in target:
        return report("include without the full path: %s" % target)
    own, other = layer_of(rel), layer_of(target)
    if other is None:
        return None if target.startswith("third_party/") else report("include outside the layers: %s" % target)
    if LAYERS.index(other) < LAYERS.index(own):
        report("include goes up a layer: %s" % target)
    if target.startswith("core/base/") and any(rel.startswith(g) for g in GPL_PROGRAMS):
        report("GPL program includes PolyForm core/base: %s" % target)
    if own == other == "plugins" and rel.split("/")[1] != target.split("/")[1]:
        report("a plugin includes another plugin: %s" % target)
    folder = module_of(target)
    outside = not module_of(rel).startswith(folder)
    shared = any(folder.startswith(s) for s in SHARED_CORE) or any(target.startswith(f) for f in FOREIGN)
    if outside and not shared and Path(target).stem != folder.split("/")[-1]:
        report("private header of another module: %s" % target)
    if own == other == "core" and outside and not shared:
        if folder.split("/")[1] != rel.split("/")[1]:
            report("core module includes another core module: %s" % target)


def comments(lines):
    """Yields (line number, text, whole line is a comment) for every comment line."""
    in_block = False
    for n, raw in enumerate(lines, 1):
        line = STRINGS.sub('""', raw)
        if in_block:
            end = line.find("*/")
            yield n, line[:end] if end >= 0 else line, True
            in_block = end < 0
            continue
        for marker in ("//", "/*"):
            at = line.find(marker)
            if at >= 0:
                text = line[at + 2:]
                if marker == "/*" and "*/" not in text:
                    in_block = True
                yield n, text.split("*/")[0], not line[:at].strip()
                break


def check_comments(lines, report):
    run, last = 0, -1
    for n, text, alone in comments(lines):
        run = run + 1 if alone and n == last + 1 else (1 if alone else 0)
        last = n
        if run == LIMITS["comment"] + 1:
            report("comment longer than %d lines" % LIMITS["comment"], n)
        for pattern, what in BANNED:
            if pattern.search(text):
                report(what, n)


def check_ram3(rel, lines, report):
    """/fs/ram3 paths are named only in core/contract; code elsewhere uses those names."""
    if rel.startswith("core/contract/"):
        return
    in_block = False
    for n, raw in enumerate(lines, 1):
        masked = STRINGS.sub(lambda m: '"' + " " * (len(m.group()) - 2) + '"', raw)
        code_end, at = len(raw), 0
        if in_block:
            end = masked.find("*/")
            if end < 0:
                continue
            in_block, at = False, end + 2
        for marker in ("//", "/*"):
            found = masked.find(marker, at)
            if 0 <= found < code_end:
                code_end = found
        if masked.find("/*", at) == code_end and "*/" not in masked[code_end + 2:]:
            in_block = True
        for literal in STRINGS.finditer(raw[:code_end]):
            if literal.start() >= at and "/fs/ram3" in literal.group():
                report("/fs/ram3 path outside core/contract", n)


def check_functions(lines, report):
    stack, start = [], None
    for n, raw in enumerate(lines, 1):
        line = STRINGS.sub('""', raw.split("//")[0])
        for ch in line:
            if ch == "{":
                kind = "scope" if OPENS_SCOPE.match(line) else "type" if OPENS_TYPE.search(line) else "code"
                if kind == "code" and all(k == "scope" for k in stack):
                    start = n
                stack.append(kind)
            elif ch == "}" and stack:
                if stack.pop() == "code" and all(k == "scope" for k in stack) and start:
                    if n - start + 1 > LIMITS["function"]:
                        report("function of %d lines" % (n - start + 1), start)
                    start = None


def check_file(path):
    rel = path.resolve().relative_to(ROOT).as_posix()
    problems = []

    def report(what, line=None):
        problems.append("%s:%s: %s" % (rel, line or 1, what))

    if any(rel.startswith(f) for f in FOREIGN):
        return problems
    lines = path.read_text(encoding="utf-8-sig", errors="replace").splitlines()
    if len(lines) > LIMITS["file"]:
        report("file of %d lines" % len(lines))
    includes = dict(include_lines(lines))
    for n, line in enumerate(lines, 1):
        if len(line) > LIMITS["line"]:
            report("line of %d columns" % len(line), n)
        if n in includes:
            check_include_spelling(rel, includes[n], lambda what: report(what, n))
    check_comments(lines, report)
    check_ram3(rel, lines, report)
    check_functions(lines, report)
    return problems


def source_files(targets):
    return [p for t in targets if t.exists() for p in ([t] if t.is_file() else sorted(t.rglob("*")))
            if p.suffix in SOURCES]


def main(args):
    files = source_files([Path(a) for a in args] or [ROOT / layer for layer in LAYERS])
    problems = [p for f in files for p in check_file(f)]
    print("\n".join(problems + ["%d files, %d problems" % (len(files), len(problems))]))
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
