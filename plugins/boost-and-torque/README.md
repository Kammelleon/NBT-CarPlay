# Boost and torque

A page in **Multimedia > Boost** with two dials: boost in bar and engine torque in Nm. It is a separate iDrive
plugin (`BoostAndTorque`) with its own installer. The main package does not contain it.

| Folder | What it is | Licence |
|---|---|---|
| `page/` | the iDrive plugin `libBoostAndTorque.so`, its layout, images and texts | PolyForm-Noncommercial-1.0.0 |
| `reader/` | `nbt_boost`, which reads boost from the engine over the MOST diagnostic tunnel | GPL-3.0-only |
| `installer/` | `boost_and_torque_installer.py`, which installs the page over SSH | PolyForm-Noncommercial-1.0.0 |
| `simulate.py` | moving sample values for a PC or QEMU run of the page | PolyForm-Noncommercial-1.0.0 |

Torque comes from the main plugin: it subscribes to CDS `engine.torque` only while
`/var/opt/hmi/data/rw/Plugins/BoostAndTorque/armed` exists and writes it to `RAM3_TORQUE`
(`apps/hmi-plugin/cds_torque.cpp`). The RAM files the page and the reader share are named in
`core/contract/boost_and_torque.h`.

## Page

The page reads the boost and torque records every tick while it has focus. Slow (1) ticks every 250 ms,
normal (2) every 150 ms and fast (3) every 100 ms. It reads the plugin folder's `speed` file each time it gets
focus; a missing or invalid file means normal. Each dial shows `--` and parks at zero when its record is missing,
invalid or stale. Live boost and torque expire after two seconds, ambient pressure after 15 seconds. Both dials
share the 41 images 55000 to 55040.

While it has focus the page writes `<ms> <period_ms>` to the want record and removes it on blur. On focus it
starts the reader from its plugin folder: a copy goes to RAM and runs with `--idle-exit 20`, its output appended
to `RAM3_BOOST_LOG`. While no boost value arrives the page starts it again after 5, 10, 20 and 40 seconds, then
every 80 seconds. A second reader ends at once on the reader's lock. The page's own log is `RAM3_BOOST_PAGE_LOG`,
one line per second with update counts, timing and the values shown.

### Startup guard

The page must stay loaded for two minutes after iDrive loads it. A boot that ends sooner leaves an `attempt`
marker, and the next start disables the page. An iDrive restart within the same head unit boot disables it too.
`disable_aacp.txt` on either USB port vetoes the start. Reinstalling clears the markers.

## Reader

`nbt_boost` reads pre-throttle pressure (DID 4205) and ambient pressure (DID 4201) from DME 0x12. The only UDS
service it sends is ReadDataByIdentifier (0x22), one request at a time.

```sh
nbt_boost --once
nbt_boost --ecu 12 --once 4201 4205
nbt_boost --period 200 --seconds 30
nbt_boost --idle-exit 20
```

`--once` reads each DID once, at least 150 ms apart, and ignores the want record. It prints every frame on the
tunnel route while a read is outstanding (`frame op= src= dst= hdrTag= len= data=`), one result line per DID
and the boost in mbar.

Continuous mode reads only while the want record is fresh (0 to 1999 ms old, period 100 to 1000 ms) and
rechecks it before every send. It reads ambient first and then every 10 seconds, and waits at least the
period after each send returns. Expired slots are skipped. Every 10 seconds with requests it prints counts,
timing and `period=<ms>` to stderr. `--period` overrides the period but still needs a fresh want record.
`--seconds N` stops after N seconds, `--idle-exit N` after the want record has been absent for N seconds.

Both modes end on an unresolved reply, a refusal or a link loss: the tunnel carries no transaction ID, so a late
reply could not be told apart. An outer `7F 31 78` or inner `7F 22 78` extends the 2 second deadline to 5 seconds.
If a valid reply arrives but the send stays blocked past the deadline, the reader reports `reply received, but the
MOST send did not return` and exits with code 3. `--verbose` keeps the MOST client's output on stdout.

The boost record is `<seq> <live_ms> <raw4205> <ambient_ms> <raw4201>` with monotonic milliseconds. The reader
writes it to a `.new` file and renames it; continuous mode clears it at start and exit.
Boost is `((2 * raw4205 - raw4201) * 10) / 256` in signed mbar.

| Exit | Meaning |
|---|---|
| 0 | completed, idle, SIGINT or SIGTERM |
| 2 | invalid arguments |
| 3 | MOST startup, registration, link or send failure |
| 4 | tunnel key 06F0 absent from the MOST registry |
| 5 | timeout, refusal or implausible pressure |
| 6 | local error: another reader runs, or a RAM file failed |

## Build

The page needs Python with Pillow, the QNX SDP 6.5.0 and the head unit's `libAppFramework.A.so` and
`libCoreFramework.A.so`. Output goes under `build/`, which git ignores.

```powershell
$env:PYTHONPATH = (Resolve-Path ../../build/boost-and-torque/deps).Path
python page/build.py --fw ../../local/hmi-libs --out ../../build/boost-and-torque/page
python -B reader/build.py
```

The page build writes `payload/` with `symbols.txt`, which lists the framework library that provides each import.
The reader build writes `build/boost-and-torque/reader/nbt_boost` and `symbols.txt`. With `--cluster <nbt_cluster>
--car-libs <extracted firmware root>` it also checks every import against the car's libraries.

## Host tests

From the repository root, in the `qnx-open-host` container with the repository mounted at `/src`:

```sh
F="-Wall -Wextra -Werror -I/src"; P=/src/plugins/boost-and-torque
for t in test_values_host test_shown_host test_guard_host; do g++ -std=c++03 $F $P/page/$t.cpp -o $t && ./$t; done
mkdir -p out
for t in test_flight_host test_schedule_host; do g++ -std=c++11 $F $P/reader/$t.cpp -o $t && ./$t; done
g++ -std=c++11 $F -I/src/platform/most-dsi -pthread -Wl,--wrap=clock_gettime $P/reader/test_transport_host.cpp \
    $P/reader/transport.cpp $P/reader/transport_events.cpp -o tt && ./tt
g++ -std=c++03 $F /src/apps/hmi-plugin/test_cds_torque_host.cpp -o tq && ./tq
```

The installer test runs on the PC: `python plugins/boost-and-torque/installer/test_installer.py`.

## Install

Put the page build's `payload/` and the reader's `nbt_boost` together in one folder next to the installer, with
`remote.py`, `elf_symbols.py` and the main installer's `nbt_aa_installer.py`, or pass `--payload <folder>`.
The SSH connection uses Paramiko 3.x and asks for the password.

| Command | What it does |
|---|---|
| `check` | checks that the head unit's framework exports every import of the page |
| `install` | writes `/var/opt/hmi/data/rw/Plugins/BoostAndTorque/` and arms the page for the next boot; keeps the speed |
| `speed 1\|2\|3\|slow\|normal\|fast` | sets the speed for the next time the page opens |
| `status` | the RAM records, the guard markers, the speed and the last page log lines |
| `logs --output <folder>` | copies the page log and the reader log |
| `boost-once`, `boost-run --seconds N` | runs the reader by hand and saves its output |
| `uninstall` | removes the plugin folder and the reader's copy in RAM |

`simulate.py <ram-directory>` writes moving samples with the PC's monotonic clock. For QEMU, point it at a
folder mapped to the guest's `/fs/ram3` and add `--follow-want`.
