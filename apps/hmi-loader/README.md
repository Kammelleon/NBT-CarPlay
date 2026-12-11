# aa_loader - libNbtAndroidAuto.so

The small library iDrive loads from `Plugins/NbtAndroidAuto`. It starts the real plugin from one of two slots.

## Slots

The plugin and everything it starts live in two slots, `NbtAndroidAutoRT/slot-a` and `slot-b`, each a complete set:
the real plugin `libNbtAndroidAutoMain.so`, its XML and texts, `boot.sh` and the programs. The file
`NbtAndroidAutoRT/slot` ("a" or "b") says which one to use.

## At each start of iDrive

1. A USB stick with `disable_aacp.txt` or the file `NbtAndroidAutoRT/disabled` disables the plugin.
2. If a new iDrive process starts after a load in this boot, BMW runs alone for the rest of the boot. The loader
   removes `keyoff` for the unproven attempt so the crash cannot be forgiven. A repeated create call in the original
   process goes to the plugin already loaded there.
3. On a fresh boot the loader tries the selected slot, then the other slot. A slot needs its plugin library and
   must have no `installing` lock and no empty `unproven` file. Its `state` file holds the attempt ID, proof flag,
   strike count and whether the key-off allowance is spent, as `<attempt ID> <0|1> <0..2> <0|1>` and a newline.
   An unreadable or malformed record blocks that slot. A slot is proven if the proof flag is set, the `proven`
   file exists. An older plugin that removed a charged attempt's `unproven` mark clears the charge, but the slot is
   checked again at its next start.
4. An unproven slot can load with zero strikes. A matching `keyoff` can forgive one strike per install or About
   selection. If neither slot can load, BMW runs alone. A proven slot can load regardless of its strike count.
5. The loader links `/fs/ram3/nbt-aa-slot` to the chosen slot for the manifest's XML, texts and images. Before
   loading an unproven slot, it commits any forgiveness, then durably writes the new attempt ID to `unproven`
   and records the charge in `state`. If a write fails, BMW runs alone. It then removes the old `keyoff`.
   A proven slot needs no flash writes. Every load publishes a fresh attempt ID and slot in `/fs/ram3/nbt-aa-loaded`.
6. The loader records `running=` and `selected=` in `/fs/ram3/nbt-aa-slot-info`. Fallback keeps the selection.
   If an install took the slot's `installing` lock meanwhile, it reports no running slot and loads nothing.
   The loader passes create and destroy calls to the plugin when it loads.
7. After two minutes the plugin marks the slot proven in `state`, clears the strike, resets the key-off allowance
   and removes `unproven` and `keyoff`. An install or About selection clears the proof. A planned reboot can
   refund the running unproven attempt's own strike.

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
