# nbt_reset - diagnosis from the head unit itself

nbt_reset talks UDS to the head unit (0x63) through its own diagnostic server: `NbtDiagHuHighApp`, HSFZ on port 6801.
It listens on every interface (its socket is bound to 0.0.0.0, from the analysis of the car's binary), so nbt_reset
connects to `127.0.0.1:6801` and needs no address at all. Its packet filter (`pf_OBD_*.conf`) only covers the
external interface. CAR-INPUT(diag-local): that it accepts and answers a connection from 127.0.0.1 is not
confirmed on the car. The car's gateway (ZGW) also passes a request back to the head unit, but its address has to be
stored and searched for and changes now and then, so nbt_reset does not use it.

## HSFZ

Specification: `apps/reset/hsfz.h`, as EdiabasLib's Ethernet interface (`EdInterfaceEnet.cs`) sends and reads it.

Frame: 4 bytes length (big endian, UDS bytes + 2), 2 bytes control word, then for control word 0x0001 (diagnosis) the
source address, the target address and the UDS bytes. The tester address is 0xF4 (EDIABAS's over Ethernet), the head
unit 0x63.

The server first acknowledges a request with control word 0x0002 (an echo), then answers with 0x0001 from 0x63 to the
tester. An alive check (0x0012) is answered with 0x0013 and the tester address. Control words 0x40 to 0x4F are
errors of the server.

Replies: `7F <service> 78` (responsePending) means wait on; `7F <service> 21` (busyRepeatRequest) means send the
request again (EDIABAS's jobs repeat it, `nbt.prg`); any other 7F is the server's refusal.

## nbt_reset - Advanced > Reboot

Advanced > **Reboot** -> "Reboot head unit now?" -> **Yes** (pages 33 / 34 of `apps/hmi-plugin/NbtAndroidAuto.xml`, code in
`apps/hmi-plugin/aa_entry_plugin.cpp`), also About's "Reboot and use slot B" and the installer after an install. It sends
UDS `11 01` (hardReset), the same request as Tool32's `STEUERGERAETE_RESET`. No HMI process is stopped.

Right before the reset, nbt_reset reads the running slot from `/fs/ram3/nbt-aa-slot-info` and the attempt ID from
`/fs/ram3/nbt-aa-loaded`. If both refer to the same running slot and its `state` still holds that ID and a
strike, nbt_reset durably subtracts one strike and sets the attempt ID to `-`. That consumes the refund and prevents
a matching key-off from forgiving an earlier strike. A running attempt whose
`unproven` is already gone was proven by an older plugin: nbt_reset commits that proof and refunds nothing. If the
head unit does not confirm the reset, the record is written back as it was. An older loader's empty `unproven` in
the running slot is removed as well, since it would block the slot after this planned restart.

Exit code: 0 reset accepted, 1 diagnostic server not reachable, 2 reset refused, 3 no answer. Log:
`/fs/ram3/nbt-reboot.log` (nbt_reset's output), the plugin's decisions in `/fs/ram3/nbt-aa-plugin.log`.
Test without a reset: `nbt_reset -n` (only connects). It needs `libsocket.so.3`, which a command run directly through
`ssh host "..."` does not find (no login profile); there, prefix the HMI's library path:
`LD_LIBRARY_PATH=/lib:/opt/sys/lib:/boot/lib:/opt/hmi/lib nbt_reset -n`. The plugin passes the HMI's environment.

In the emulator a fake server plays `NbtDiagHuHighApp` (`tools/emulator/fake_diag.c`, docs/DEVELOPMENT.md).

## From a PC: `tools/car/nbt_reset.py`

The same reset from a laptop on the ENET cable, through the car's gateway (from the laptop the gateway is the way in),
Python 3 standard library only:

    python tools\car\nbt_reset.py                 find the gateway with the HSFZ 6811 broadcast, then reset
    python tools\car\nbt_reset.py --host IP       skip discovery, use this gateway address
    python tools\car\nbt_reset.py --type 2        1 hardReset (default), 2 keyOffOnReset, 3 softReset
