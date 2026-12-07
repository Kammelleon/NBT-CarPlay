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

## Checked on a PC, not in a car

- The four C files and the plugin compile with the open QNX 6.5 toolchain without new warnings, and their objects need
  no name from outside that the same files of release 2026.12.04.13 do not need.
- The loop of `boot.sh`: `sh scripts/test-boot-log-loop.sh` (dash, bash, mksh, ksh93).

Not checked: the head unit's own commands (`pidin info`, `df -k /fs/ram3`) and the cost of the close watch there.
