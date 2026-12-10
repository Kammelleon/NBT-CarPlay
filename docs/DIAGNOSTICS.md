# Diagnostics added in NBT-CarPlay

Log entries and log keeping only. Nothing here decides when the picture is shown, how the iPhone is opened or when a
session ends. The one thing that is more than a log line is one more subscription to the car's data
(`hmi.graphicalContext`, below), which a file turns off.

Where the logs are: in RAM under `/fs/ram3` (gone with a restart) and, copied by `boot.sh`, in the package's folder on
flash, `/var/opt/hmi/data/rw/NbtAndroidAutoRT/logs` (the previous start's set: `logs.prev`). The installer's `logs`
command fetches both.

## What is kept, and when

`boot.sh` copies the RAM logs to `logs/` whenever one of these changes (checked every 5 s):

- the service's state (`/fs/ram3/nbt-aa-state`),
- the parking assistant's state (`/fs/ram3/nbt-aa-pdc`),
- reverse gear in or out (`/fs/ram3/nbt-aa-gear`, value 2),
- the picture hidden or not (`/fs/ram3/nbt-aa-hidden`).

Each change is a line in `logs/states.txt`.

**Close watch:** `touch /var/opt/hmi/data/rw/NbtAndroidAutoRT/logs.fast` (no restart needed; remove the file to end
it). While it exists there is also a copy every 5 s for a minute after each change, and one a minute while a session
runs (`still:` lines in `states.txt`). A reset by BMW's watchdog changes nothing first, so without this its last
minutes leave no trace. Each copy writes about 100 KB to the flash: for a test drive, not for good.

Files in `logs/` beyond the earlier ones:

| File | What |
| --- | --- |
| `carplay-last.log` | the last 400 lines of the newest `carplay-N.log` |
| `slog-usb.txt` | system log: `medialaunch`, `EHCI`, `ipod_i2c`, `Reading reg`, `BT-Service` (the car's own handling of an iPhone on USB, and Bluetooth) |
| `slog-wal.txt` | system log: layer 1024 (`EARLYVIDEO`) whenever its visibility is not `0 => 0` |
| `system-now.txt` | close watch only: time, `pidin info` (free memory), `df -k /fs/ram3`, `pidin -p Connectivity` (which thread waits, and for whom) |

## New log lines

`carplay-N.log` (nbt_carplay):

- `acp: certificate N bytes, checksum X, read in M ms` — the checksum of the certificate read from the car's Apple
  chip. It must be the same in every session; a different one next to a refused authentication means a damaged read.
- `usb: first scan failed: B busy, G gone, O other; device D: H handler(s) found, T more scans, attached | not attached`
  — why the car's iPod handlers were ended and what came of it.
- `usb: attach to device D configuration C interface I: text (code)` — every failed attach with its error number.
- `usb: VVVV:PPPP device D configuration C interface I, bus B generation G` (the arrival line, with the bus and the
  generation added; `(not kept: the table is full)` when the 64 places are used up) and `usb: removed: device D
  configuration C interface I, bus B generation G` — every arrival and removal.
- `screen: nothing from the iPhone for 3 s (frames decoded | not decoded, the page is hidden | on screen)` and
  `screen: the iPhone sends again after about N s of nothing` — a stream that falls silent altogether.
- `screen: the write into the decoder's FIFO took M ms` — a write of a second or more, said when it is over.
- `screen: stream ended after N frames (closed by us | the program is ending | by itself: ...)`.
- `screen: closing: waiting for the stream's thread` / `... ended after M ms` — a `waiting` without its `ended` is a
  thread that never came back (for instance from a write into the FIFO).

`native.log` (native_service):

- `nbt_carplay session N ended after M ms (early runs so far: K)`, and after three early runs whether and which device
  is left alone.

`nbt-aa-plugin.log` (the iDrive plugin):

- `PDC S: was active A, hidden H, over our page P, return pending R` — every status of the parking assistant with what
  it met.
- `hold state: focus, picture kept hidden: parking assistant on` — in place of the entry that said "picture shown"
  while the picture stayed hidden.
- `parking assistant on again before its return was handled` — an off and an on within one poll.
- `ctx <value>` — what iDrive reports as its current screen (`hmi.graphicalContext`), at most 5 values a second, long
  values continued in `ctx+` entries. Meant to show whether the parking screen's end can be told from it. On a head
  unit that does not know the name the only entry is `ctx {"error":400}`. The value can hold a menu's title, so mind
  where this log goes. `touch /var/opt/hmi/data/rw/NbtAndroidAutoRT/ctx-log.off` and a restart leave it out.

## What the entries say about two open pull requests

Neither pull request is applied here. The entries show whether what each of them assumes happens in a car.

**valinet/nbt-android-auto 5** (USB: skip removed instances, wait for a quiet bus, end the iPod handlers only on
"busy"):

- An attach to an instance that was already removed: a `usb: removed: device D ...` followed by `usb: attach to device
  D ...: No such device (19)` for the same device and generation.
- The iPod handlers ended without anything being busy: `first scan failed: 0 busy, G gone ...` with `H handler(s)
  found` above zero.
- Whether 2 s without arrivals or removals would have come before the first attach: the times of the arrival and
  removal lines before the first `attach` line.
- A device number used again by a new connection (matching by number alone would then hit the new one): the same
  device number with another generation.

**JayJay3071/nbt-android-auto 47** (ask for a key frame also when the iPhone sends nothing at all):

- Its case is `screen: nothing from the iPhone for 3 s (frames not decoded, the page is on screen)`: the page is back,
  and no message came that would let the program notice. Without that entry in a drive where the picture stayed
  away, the cause was elsewhere.
- The normal return is `screen: page on screen: key frame asked for`, then `screen: key frame: decoding again`.

## Session journal, log limits and the unit's fingerprint (2026-12-08)

Written so that a report says what happened without anyone typing a command, and so that no log can grow without a
limit. Log keeping only, as above; PC-tested, not car-tested.

**`sessions.log`** (flash, in the package folder; `native_service`): one line per event, `<seconds since the head
unit started> <text>`:

```
12.345 service start pid=1234
29.200 session 7 start kind=carplay bus=0 dev=2
857.900 session 7 end kind=carplay session_ms=828700 exit=0 by=self result=UNPLUGGED phase=VIDEO ran_ms=828100 ...
```

- `exit=N` / `signal=N` is the program's wait status; `by=service` means the service ended it (then `signal=15` is the
  service's own SIGTERM), `by=self` that it was found ended.
- `result=` and `phase=` come from the last line of `nbt_carplay`'s log (`summary: ...`, below). Only a line of that
  exact kind is taken: only the time stands in front of `summary:`, then come `result=` and `phase=` with capital
  letters, digits and `_`, then words of the form `name=number`, one space apart. A word that does not fit ends
  the taking (the last one, which the read may have cut) or drops the line (any other), so no name or number from
  a log can get into the journal.
- A session with a start line and no end line before the next `service start` ended with the service: a reset of the
  head unit, power off, or a restart of the service.
- Bounds: `sessions.log` is renamed to `sessions.log.1` when it passes 32 KB (two files at most), and at most 30 lines
  are written in any minute (the next written line says how many were left out). No `fsync()`.
- How long a line takes to write on the head unit's flash is not measured yet: a write of 50 ms or more is followed
  by `journal: the line before this one took N ms to write`.
- The length of a CarPlay run that decides "ended early" (under 60 s) is taken before the journal is written, as it
  was before the journal existed.

**`nbt_carplay`'s last log line:** `summary: result=<CODE> phase=<PHASE> ran_ms= usb_ms= link_ms= pair_ms= iap2_ms=
setup_ms= first_frame_ms= frames=` (a step that was not reached is left out). `phase` is the last step reached,
`result` why the program ended; both lists are in `plugins/carplay/cp.h`. The program's exit status is unchanged (0, 1
or 2). `stuck: phase=<PHASE> for <n> s`: the phase is 30 s old and no frame came (a line, nothing is ended; said
while the link runs and during the wait for "Trust"). A `say()` line that repeats is limited per place in the code: 16 at once, then one a second, the next printed
one ends with `(+N more)`.

**Logs in RAM** (`/fs/ram3/nbt-aa-native`): a log that passes 128 KB is copied to `<name>.head` (the first time) or
`<name>.1` (later) and cut; the logs of sessions older than the last two are deleted when a session starts. `boot.sh`'s
copies read across such a cut, also the first one (`native-before.log`, `*-before.log`).
- RAM comes first: the cut is made even if the copy cannot be written, and at most 512 KB are copied: of a larger
  log `.head` keeps the beginning and `.1` the end. What a program writes between the end of the copy and the cut
  is lost.
- The service looks at the logs every 5 s while it stays in one state, not at the moment a session starts or ends
  (the length of a session is measured without it).
- A log that grows fast is cut at every look (every 5 s). A log is only left alone for good if, after a cut, it begins
  with a zero byte: its program does not append, and cutting it frees nothing. If that first byte cannot be read,
  nothing is decided and the log is looked at again.
- `sessions.log` gets one line for a log's first cut, for a cut of 50 ms or more, and for everything that went wrong
  (`log guard: ...`).

**`knob.log`:** every line starts with the time since the head unit started, written as in the CarPlay session log
(`  857.932 [Knob->AA] ...`), so a key press can be put next to a line of the session log.

**`logs/fingerprint.txt`** (`boot.sh`, once per start of the service): the package's `VERSION`, the restart guard's
count, whether iDrive loaded the menu entry in this start, iDrive's `version.txt`, the package folder's listing, the
`cksum` of every program in it, free space on `/fs/ram3` and the package's disk, and at the first state how many
threads each of our programs has. `logs/slog-version.txt`: the system log's `Application Version` line. No serial
number, name or address is written.

**Limit of the copies to flash:** at most 30 copies in 5 minutes for changes (the car logs of 2026-12-06 show at most
15 changes in any 5 minutes of normal use). Changes over that still go to `states.txt`; one copy makes up for them when
the 5 minutes are over. The close watch (`logs.fast`) is not limited. The heartbeat file `alive` is written with these
copies (and on its own slow schedule), so it has the same limit.

**The installer's zip:** `summary.txt` (from `sessions.log`: starts of the service, sessions, how they ended by kind,
result and phase, the last twelve in full) and `privacy.txt`. `LINES_LEFT_OUT` in the summary: a session has no end
line and the journal was at its limit of 30 lines a minute (the `service start` line counts), so nothing can be said
about its end. Before a text file
goes into the zip, on the PC: of a device address only the first three bytes stay; the phone's name (`name: "..."`,
`iPhone "..."`), the Wi-Fi network's name, a dialled number (`InitiateCall ...`, `dial ...`), the rows of the
telephone lists in `knob.log` (recent calls, favourites, the call's lists), pairing identifiers, IPv6
link-local addresses (they are made from the device address), serial numbers, 17 characters shaped like a vehicle
number and `+` telephone numbers are replaced; `privacy.txt` lists each changed file with its counts. A file counts
as text unless it has more than four zero bytes and they are more than one byte in a hundred. It is a filter of
shapes: a serial number without a
label is not found, and a 17 character build name may be replaced. Look through the zip before posting it.

## Checked on a PC, not in a car

- The four C files and the plugin compile with the open QNX 6.5 toolchain without new warnings, and their objects need
  no name from outside that the same files of release 2026.12.04.13 do not need.
- The loop of `boot.sh`: `sh scripts/test-boot-log-loop.sh` (dash, bash, mksh, ksh93; the 2026-12-08 additions:
  dash and bash).
- The journal and the log limits: `src/android_auto/test_native_journal_host.c`, and with real files and the
  service's own code `src/android_auto/test_native_guard_host.c` (needs `fork()`: Linux, not Windows); the summary
  line and the repeat limit: `plugins/carplay/test_util_host.c`; the time in `knob.log`: `src/android_auto/knob/test_log_stamp_host.cpp`; the
  installer's summary and filter: `installer/test_installer_safety.py`.

Not checked: the head unit's own commands (`pidin info`, `df -k /fs/ram3`) and the cost of the close watch there.
