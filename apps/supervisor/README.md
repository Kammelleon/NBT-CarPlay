# Supervisor (native_service)

`nbt_native_service.c` is the supervisor of the Android Auto and CarPlay chain on the head unit. The pure parts of its
journal and log guard are in `nbt_journal.h`; PC tests are `test_native_journal_host.c` and `test_native_guard_host.c`.

## Session journal

The journal is `/var/opt/hmi/data/rw/NbtAndroidAutoRT/sessions.log` on flash. One line per event:

```
<seconds since boot>.<ms> <text>
12.345 service start pid=1234
29.200 session 7 start kind=carplay bus=0 dev=2
857.900 session 7 end kind=carplay session_ms=828700 exit=0 by=self result=UNPLUGGED phase=VIDEO ran_ms=828100
```

Rules:

- At most 30 lines are written in any 60 seconds. Lines left out are counted and the next written line ends with
  `(+N lines not written)`.
- Text outside printable ASCII becomes `?`, so a line is always one line of plain text.
- A line is at most `NJ_LINE` (512) bytes with its newline.
- A wait status is written as `exit=N`, `signal=N`, or `status=0x...` with the raw value.

### Summary of a CarPlay session

nbt_carplay ends its log with `<time> summary: result=<CODE> phase=<PHASE> key=value ...`. The service reads the last
`NJ_SUMMARY_TAIL` (600) bytes of that log and copies what follows `summary: ` into the end line of the session. The
journal is on flash and must never hold the name or number of a phone, so only text of the exact shape nbt_carplay
writes (`cp_summary_text`) is taken:

- In front of the mark, back to the start of the line, there may only be the time: digits, `.` and spaces. A line of
  another kind that quotes the mark has text there and is not taken.
- After the mark come words with single spaces between them: `result=` and `phase=` with capital letters, digits and
  `_`, then words of the form `<small letters and _>=<digits>`.
- A last word that does not have this shape is left out. So is a last word that may be cut, because no end of line
  follows it (the program ended inside its last write, or the line is longer than the buffer): a number cut short is
  another number.
- Any other word that does not have the shape means the line is not taken at all.

At most `NJ_SUMMARY_MAX` (320) characters are taken.

### Per-session log names

The service names the logs of a session `<kind>-<N>.log` (kinds: capture, decoder, hwvideo, nbt_decoder, carplay).
Logs of sessions N-3 and older are removed when session N starts; `window.log`, `knob.log` and similar names are never
touched.

## Tests

Both tests run on a PC; the build line is at the top of each file.

- `test_native_journal_host.c` checks `nbt_journal.h`: the line format, the limit of 30 lines per minute with its
  `+N` note, what is taken from the end of nbt_carplay's log, the text for a wait status and the per-session log names.
- `test_native_guard_host.c` runs the size guard of the RAM logs with real files and real writers (needs `fork()` and
  POSIX files, so Linux or QNX). It checks that:
  - a log over the limit written with `O_APPEND` is copied whole to `<name>.head` and cut, and its writer goes on at
    the new start;
  - a log that grows faster than the limit between two looks is cut again and again (to `<name>.1`) and never
    switched off;
  - a log whose writer does not append (a gap of zero bytes after the cut) is never rotated again;
  - a copy that cannot be written does not stop the cut;
  - a very large log is cut with a bounded copy;
  - a log whose program is gone is left alone;
  - the journal gets its lines.

  The behaviour of the head unit's RAM disk itself is not checked.
