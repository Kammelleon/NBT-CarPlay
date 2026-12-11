# aa_loader - libNbtAndroidAuto.so

The small library iDrive loads from `Plugins/NbtAndroidAuto`. It starts the real plugin from one of two slots.

## Slots

The plugin and everything it starts live in two slots, `NbtAndroidAutoRT/slot-a` and `slot-b`, each a complete set:
the real plugin `libNbtAndroidAutoMain.so`, its XML and texts, `boot.sh` and the programs. The file
`NbtAndroidAutoRT/slot` ("a" or "b") says which one to use.

## At each start of iDrive

1. A USB stick with `disable_aacp.txt` or the file `NbtAndroidAutoRT/disabled` disables the plugin.
2. If a new iDrive process starts after a load in this boot, the loader restores that attempt's `unproven` mark.
   iDrive runs without the plugin for the rest of the boot. A repeated create call in the same process goes to the
   plugin already loaded there.
3. The loader tries the selected slot first, then the other slot. A slot needs the real plugin library and must
   have no `installing` lock. The installer holds that lock while it writes a slot.
4. An `unproven` mark blocks the slot unless `keyoff` records the same attempt ID and the slot has no `retry` mark.
   The loader sets `retry` before using that one ignition-off retry. An empty legacy `unproven` mark blocks the slot.
5. The loader links `/fs/ram3/nbt-aa-slot` to the chosen slot. The manifest's XML, texts and images use this link.
   Before loading the plugin, the loader writes the new attempt ID to `unproven`, clears the old `keyoff` and
   records the slot and ID in `/fs/ram3/nbt-aa-loaded`.
6. The loader records `running=` and `selected=` in `/fs/ram3/nbt-aa-slot-info`. Fallback leaves the selection
   unchanged. The loader passes create and destroy calls to the plugin when it loads.
7. After two minutes the plugin clears its attempt's `unproven`, `keyoff` and `retry` marks. Choosing the slot in
   About or installing it clears those marks too. The reset utility clears the running slot's `unproven` before
   its own reboot.

## The USB stick

A file `disable_aacp.txt` at the root of a USB stick (`/fs/usb0`, where a stick appeared in the car; `/fs/usb1` for a
second one), whatever its content, overrides everything else: nothing is loaded at this start. The file is only looked
for, never opened, and nothing is written about it. CAR-INPUT(usb-stick): whether the car has mounted the stick by the
time iDrive creates the plugin (`docs/CAR_INPUTS.md`).

## Build

Built with no library (no NEEDED entry, no start files, `tools/build/build_qnx.py`): the functions come from the
`libc.so.3` iDrive itself runs on, which the real plugin's version does not change. No constructors, no allocation,
no errno; C only.

## Host test

Build and run from the repository root on Linux.

```sh
gcc -std=gnu99 -Wall -Wextra -Werror -I. apps/hmi-loader/test_loader_host.c -o test_loader_host && ./test_loader_host
```
