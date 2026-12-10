<!-- SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0 -->
# core/base

Small helpers with no state that several programs share word for word: today only `clock_ms` (`clock.c`, `clock.h`),
the monotonic clock in milliseconds.

## Licence

Every file here is under PolyForm-Noncommercial-1.0.0 (the text comes from the supervisor). Of the shipped programs
only PolyForm ones link it: native_service (apps/supervisor) and nbt_knob (apps/knob). The header has `extern "C"`
guards, so C++ programs call the same name; nbt_knob builds `clock.c` with its C++ flags like the rest of its sources.
The supervisor's host guard test (`apps/supervisor/test_native_guard_host.c`) includes `clock.c` textually, as it
included the supervisor's own copy before.

The GPL-3.0-only programs keep their own clocks. One file has one licence (NOTICE.md):

- nbt_decoder, nbt_carplay with its a2i shim, nbt_reset and libNbtAndroidAuto.so are Valentin Radu's GPL code; its
  additional permission covers the head unit's libraries only, not PolyForm files.
- nbt_cluster is JayJay3071's GPL code. Its separate permission does not matter here: the project rule keeps every
  GPL-3.0-only program off `core/base/`, and the check covers the cluster like the others.

`tools/check/check_rules.py` reports a file of those programs that includes anything from `core/base/`.

What may come here: code that already exists in the same form in two PolyForm programs; move it and verify that the
generated instructions and call targets match. A helper with state (log line helpers, rate limits) stays with its
program.
