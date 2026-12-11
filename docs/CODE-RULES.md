# Code rules

These rules apply to every new or moved file. Old files follow them once the refactor reaches them.

Everything in the repository is written in English: code, comments, documentation and commit messages.

## Layout

```
apps/        one folder per program in the package: main and wiring only
plugins/     android-auto, carplay, boost-and-torque
core/        services every plugin shares
platform/    thin wrappers over the car's libraries and QNX
```

1. Includes go down only: `apps -> plugins -> core -> platform`. A plugin never includes another plugin.
2. A folder is a module. Its public header has the folder's name (`core/video/window/window.h`). Everything else in
   the folder is private to it.
3. Includes use the full path from the repository root: `#include "core/video/window/window.h"`.
4. Only `platform/` loads the car's libraries (`dlopen`, `dlsym`).
5. Modules in `core/` do not include each other. They share data through `core/contract/`, which is the one place
   that names the state files and FIFOs. `core/base/` (time, logging) is open to every module.
   `core/base/`, `core/contract/`, `core/supervisor/` and `core/knob/` are shared folders with public headers
   throughout. `core/base/` may be linked only by programs of its licence pool (PolyForm, see `core/base/README.md`);
   `tools/check/check_rules.py` reports a GPL-3.0-only program that includes it.
6. The supervisor may include headers from a plugin's `launch/` folder, and each app may include headers from a plugin's
   `<app>/` folder with the same name as that app.
7. Tests sit next to the code they test.

## Size

| What | Limit |
|---|---|
| File | 150 lines |
| Function | 50 lines, from its opening brace to its closing brace |
| Line | 120 columns |
| Public header | one screen |

A file that needs a section banner is two files.

Code under another licence (`platform/most`, `platform/dsi`, the NBT-AAD session core, `third_party/`) keeps its
original shape and notices. The limits do not apply to it, and any of its headers may be included.

## Names

- A name says what the thing is, not how it is built or when it was added.
- State has one owner. No `g_` globals shared between files: the owning module exposes functions.
- A number with a unit carries the unit in its name: `repeat_ms`, `au_limit_bytes`.

## Comments

The default is no comment. Small functions and plain names say what the code does.

Write a comment only for something the code cannot show:

- a quirk of the car, the phone or a library;
- an order of calls that must not change;
- where a measured number comes from.

Rules:

1. Two lines at most. Longer explanations go to `docs/`, and the comment may name the file.
2. No history and no test records. No dates, no "user asked", no "car-tested" or "not car-tested", no car, phone
   or unit a change was tried on, no "was", "previously", "moved from". That is what the commit message is for.
3. Do not retell the code. No "this function", "here we", "first ... then".
4. No decoration: no banners, no tables, no arrows, no capitals for emphasis, no "Note:".
5. No filler: "simply", "just", "safely", "properly", "robust", "ensure", "make sure".
6. A file starts with the SPDX line and one line saying what the module is for.
7. A comment after a declaration is a few words: the unit, or the lock that guards it.
8. One-line comments start lowercase and have no full stop.
9. A `TODO` names an issue number, or it is not written.

### Examples

Before:

```c
// --- pause / resume Android Auto when the audio source leaves / returns to AUX (see the header) ---
bool g_wePaused = false;         // the last pause came from us (resume only then)
long long g_auxLeftMs = -100000; // when onSource paused on source leave (under g_auxMx)
```

After, in `core/audio/source/aux.cpp`:

```c
static bool paused_by_us;
static long long left_aux_ms = -100000;  // under aux_lock
```

Before:

```c
// Mapping wanted by the user (2026-11-06):
//   turn            -> AA rotary (keycode 65536, delta)   = focus forward / back in Android Auto
//   push            -> DPAD_CENTER (23)
```

After: the table moves to `docs/INPUT.md`. The code keeps named constants and no comment.

A comment worth keeping:

```c
// QNX printf drops non-ASCII bytes from the format string
snprintf(text, sizeof text, "%.1f %s", outside, DEGREE "C");
```

## Commits

- One commit is one step that makes sense on its own: one fix, one feature, one move. Unrelated changes go into
  separate commits, even when they were made on the same day.
- The title is a plain sentence a person would write, in English, without a full stop: "Fix the reset when shifting
  into reverse", "Move the experiments folder to the attic branch". A prefix names the part when it helps:
  "CarPlay: controller tilts move the focus".
- No lists of unrelated changes in one title, no "and various fixes", no "groundwork", no "WIP".
- The body is optional. When there is one, it says why, not what the diff already shows.
- A commit builds and its tests pass, so any commit can be checked out, built or reverted on its own.

## Checks

`python tools/check/check_rules.py` checks what a script can see: include direction, private headers, the size
limits, comment length, dates, test records, the banned words, /fs/ram3 paths written outside `core/contract/` and
a GPL-3.0-only program that includes `core/base/` (PolyForm, see `core/base/README.md`). Its cases are in
`tools/check/test_check_rules.py`.
It catches mistakes in code written in the project's style; it is not a C preprocessor and does not try to defeat
deliberate evasion, so review still reads every include.
Run it before every commit.

`tools/build/build_all.py` runs `tools/check/ratchet.py` before it builds. The old code still breaks the rules, so
`tools/check/baseline.txt` holds how many problems each file has today. The build stops when a file gets more problems
than its line allows, or when a file that is not listed has any. When a file gets better, run
`python tools/check/ratchet.py --update` in the same commit so the lower count becomes the new limit.

The build also runs `tools/check/check_shell_names.py`: the shell scripts in `apps/boot/` cannot include
`core/contract/`, so it checks that every /fs/ram3 path they write is listed there.
