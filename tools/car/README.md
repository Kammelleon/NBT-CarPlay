# On-car tools: notes that do not fit in code comments

These are small programs that run on the head unit over SSH. They are diagnostics and tests, not part of the product.

## nbt_a2i_beep

`nbt_a2i_beep ENDPOINT BEEPS [COOKIE]`, for example `nbt_a2i_beep input_stereo_0 2`, writes BEEPS short 880 Hz beeps
(48 kHz, 16 bit, stereo PCM) directly into one io-amp input through the A2I client library of the NBT
(`/opt/sys/lib/liba2i_client.so`). It tells which input is audible, which is the first step towards Android Auto media
audio without Bluetooth. The API and the 76-byte config layout come from the NBT-AAD reference
(`include/a2i_client.h`, `audio/a2i_stream.cpp`); the library is loaded with dlopen only.

`COOKIE` is `legacy` (0x05555555, the default: the library starts the stream on the second write) or `factory`
(0x0ABABABA). The process ends itself after at most 15 s (alarm). The beeps are 0.25 s long with 0.3 s gaps, after a 0.5 s
lead-in and followed by a 1 s tail.

## nbt_hmi_peek

nbt_hmi_peek watches values in the running HMI (HmiMain3D) through `/proc/<pid>/as`, read only. Nothing is written to
the HMI. It first checks that the running HmiMain3D is the analysed build (the bytes of the instructions that use the
global) and does nothing otherwise.

Why: `CHmiApplicationManager::activateMacroApplication` (0x80b64a8 in the analysed build) keeps the application to return
to when the parking, side view or night vision screen goes, in a global (0x98bf47c). The global is set from the active
application when the parking screen opens, unless that is a macro application itself (10 parking, 11 side view, 12 night
vision), and it is used when the screen closes. For applications 1 and 2 (radio and multimedia, the entertainment
applications) the return goes to the screen of the current audio source (CHmiBestStateService), for 0 and 14 to state
0x35a, and for any other application to that application itself. With the applicationType "Multimedia" the value was 1 and
the parking screen stayed, because the source f6 has no screen of its own in the front HMI. With "OnlineServices" it is 7
and iDrive comes back into the app.

The tool shows the value as it changes, together with the parking state (`/fs/ram3/nbt-aa-pdc`, the plugin's CDS copy)
and whether the picture is hidden. It is a diagnostic for the case that the return goes wrong again.

Usage: `nbt_hmi_peek [-o FILE] [-d] [seconds (default 120)] [address ...]`, addresses in hex for more u32 values.
`-o FILE` writes the log there itself, every line at once; `-d` (with `-o`) runs in the background, off the SSH session,
and the parent returns at once. `NBT_HMI_PID=<pid>` names the HMI process when the search by name fails.

Details: the executable path of a process is read like pidin does, with `DCMD_PROC_MAPDEBUG_BASE` on `/proc/<pid>/as`,
because `/proc/<pid>/exefile` finds nothing on this QNX. The log is flushed after every line, because a buffered file
stayed empty while the tool ran. A value is read with lseek and read on `/proc/<pid>/as`. The pid is the one of the
process whose executable path holds "HmiMain" (when none, the processes with "hmi" in their path are listed).

## nbt_key

nbt_key is a test tool that sends an iDrive controller key to the HMI as if the controller had sent it. It needs
`LD_LIBRARY_PATH=/opt/sys/lib:/lib:/usr/lib` (DSI library).

Why: in the Android Auto split-screen mode a tilt right moves the iDrive focus into the split screen, and the focus event
of the plugin does not bring it back quickly. A BACK pressed right after fixes it. nbt_knob only observes, so iDrive cannot
be kept from seeing the tilt; the idea is to answer it with a BACK.

The controller of this car speaks the older "CCS" protocol, not C46/C47. The message is `E5/01 fkt C20 PushButton`, op
Status, source 3002 to destination 2025 (the MOST client of the HMI), 7 bytes, one event per message:

| byte | meaning                                                       |
|------|---------------------------------------------------------------|
| 0    | sender, 01                                                    |
| 1    | receiver, 1D                                                  |
| 2    | message counter (+1 per C20 message; 0xFF means "ignore" in the firmware) |
| 3    | 1 pressed, 0 released                                         |
| 4    | tilt (2 is right)                                             |
| 5    | cluster: 00 for hard keys, 1D for a tilt                      |
| 6    | sensor: the hard key bit (02 is BACK), 01 for tilts           |

Observed: BACK is `01 1d 67 01 00 00 02` and `01 1d 68 00 00 00 02`; tilt right is `01 1d 69 01 02 1d 01` and
`01 1d 6a 00 00 1d 01`. A C47 message to the own device id 0x2065 with the own sender does nothing. The message is
therefore a copy of the controller's: the same source (3002) and destination (2025) as the last C20 of the controller,
with its counter continued. Open questions: does the MOST server deliver a message to a local client (2025) when it comes
from another local client, and does the HMI accept a faked sender. The device registers the same controller keys as
nbt_knob (0xE510, 0xE503, 0xE505, 0xE512, 0xE514, 0xE501, 0xE502), so the E5 messages are delivered to the tool.

Commands:

| command                        | what it does                                                                        |
|--------------------------------|-------------------------------------------------------------------------------------|
| `nbt_key --watch [N]`          | prints every E5 message for N s (default 15)                                        |
| `nbt_key back [N]`             | waits up to N s (default 20) for a tilt right and, when it is released, sends BACK (pressed, released 100 ms later) with the addresses of the controller and the next counters |
| `nbt_key source [N]`           | asks the audio source master for the current source and prints every FBlock 03 message for N s (default 5); reads only |
| `nbt_key cm <fkt> <op> [hex bytes...]` | sends one ConnectionMaster message (03/00) to 100E from the own device id and prints every FBlock 03 answer for 2 s |
| `nbt_key trip [N] [address]`   | the trip computer as iDrive gets it from the cluster; reads only                    |

`source`: the source status as seen on the car is 100E to HMI, `03/00 fkt C03` op Status, 5 bytes, byte 3 is the source
(BB AUX, C7 Bluetooth, 01 radio). The command sends a Get `03/00 C03` and a notification registration
`03/00 fkt 001 {01, our id, 0C 03}`, both to 100E from the own device id, so the answer comes back to the tool.

`cm`: MOST error answers (op F) are decoded (05 is a wrong length, 06 is parameter n wrong, and so on). It is for finding
the source switch command: the HMI sends `03/00 fkt 053 op 6` (StartResultAck) to 100E on every switch.
ConnectionMaster methods, from the method table of CPxyConnectionMaster in HmiMain3D:

| fkt | name                       | data                                                              |
|-----|----------------------------|-------------------------------------------------------------------|
| 053 | BuildHighSyncConnection    | {handle hi, lo, connection hi, lo}, 4 bytes (5 gives error 05)    |
| 054 | RemoveHighSyncConnection   | {handle hi, lo, connection hi, lo}                                |
| C03 | HighSyncConnectionTable    | status: {00 00} then per connection {id hi, lo, state}            |
| C05 | HighSyncConnectionControl  | not used                                                          |

The state is 00 for playing and 04 for muted by an interrupting connection. Examples:

- `cm 053 6 00 10 00 bb`: AUX as the main source.
- `cm 053 6 00 11 00 b8`: browser, interrupting. The main source is muted, `input_stereo_3` is heard, and the steering
  wheel still acts on the main source.
- `cm 054 6 00 12 00 b8`: removes the browser connection again, and the main source is back.

`trip`: the CPxyKombiInterface of HmiMain3D is FBlock E0 instance 00 (the factory calls `new CPxyKombiInterface(0)`, whose
base constructor takes (0xE0, inst)). Its properties are registered with function ids (0x8bd0019 and following):

| fkt | name                        | status                                    |
|-----|-----------------------------|-------------------------------------------|
| 509 | BordcomputerAverage         | u16, u16 x4 (12 bit), u8 (0..3), u8 (0..7) |
| 510 | BordcomputerTravelStart     | u16, u16, u8, u8, u8, u8 (0..15)          |
| 511 | BordcomputerTravelData      | u16, u16 (12 bit), u8, u16, s16           |

The field ranges come from the decoder of each property (vtable slot 6); the meanings are not traced. The command sends
a Get for 509, 510 and 511 and a notification registration `{01, our id, fkt}` for each to the address (default 0101, the
cluster, as HUDTerminal), then prints every E0 message for N s (default 30). The notifications are cleared again
(`{02, our id, fkt}`), as nbt_knob clears its source notification.

The tool ends with `_exit(0)`, like the other MOST tools, to avoid DSI teardown races.
