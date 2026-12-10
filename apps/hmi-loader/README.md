# aa_loader - libNbtAndroidAuto.so

The small library iDrive loads from `Plugins/NbtAndroidAuto`. It starts the real plugin from one of two slots.

## Slots

The plugin and everything it starts live in two slots, `NbtAndroidAutoRT/slot-a` and `slot-b`, each a complete set:
the real plugin `libNbtAndroidAutoMain.so`, its XML and texts, `boot.sh` and the programs. The file
`NbtAndroidAutoRT/slot` ("a" or "b") says which one to use.

## At each start of iDrive

1. Nothing is loaded when a USB stick with `disable_aacp.txt` is in the car, or `NbtAndroidAutoRT/disabled` exists.
2. The selected slot is taken when it is valid, else the other one when that is valid, else nothing. Valid: the real
   plugin is there and the slot has no "unproven" mark. The loader sets the mark before it loads the real plugin; the
   real plugin removes it after 2 minutes of running, and nbt_reset removes it before a reboot of ours. A slot whose
   start crashed iDrive or the head unit once is therefore not started again. The installer sets the mark while it
   writes a slot, so a half written slot is not started either. A fallback does not change the slot file: About shows
   it, and choosing a slot (About, the installer) clears its mark.
3. `/fs/ram3/nbt-aa-slot` is linked to the slot (a process manager link, in RAM, like boot.sh's link for natp). The
   manifest's XML, texts and images paths go through it: BMW's PluginApp reads them in the real plugin's `create()`.
4. `/fs/ram3/nbt-aa-slot-info` (`running=`, `selected=`) is written for the installer and nbt_reset.
5. The real plugin is loaded the way iDrive loads plugins (`dlopen` with `RTLD_NOW | RTLD_LOCAL`, libCoreFramework's
   `DynamicLibrary::load`) and `create()` and `destroy()` are passed on to it. When nothing is loaded, `create()`
   returns no app.

## The USB stick

A file `disable_aacp.txt` at the root of a USB stick (`/fs/usb0`, where a stick appeared in the car; `/fs/usb1` for a
second one), whatever its content, overrides everything else: nothing is loaded at this start. The file is only looked
for, never opened, and nothing is written about it. CAR-INPUT(usb-stick): whether the car has mounted the stick by the
time iDrive creates the plugin (`docs/CAR_INPUTS.md`).

## Build

Built with no library (no NEEDED entry, no start files, `tools/build/build_qnx.py`): the functions come from the
`libc.so.3` iDrive itself runs on, which the real plugin's version does not change. No constructors, no allocation,
no errno; C only.
