# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Valentin Radu
"""The BMW NBT Emulator's iDrive controller as the car's: keys on MOST (user 2026-12-06: emulate what our programs
expect, don't change them for the emulator).

In the car the controller sends its events on MOST, FBlock E5 instance 01 (the older CCS protocol): C10 knob turns,
C20 keys {01, 1D, counter, status 1 pressed / 0 released, tilt 1 up 2 right 4 down 8 left, cluster 00 hard keys /
1D tilt / 1E knob, sensor (hard key bit: 01 MENU, 02 BACK, 04 OPTION, 08 COM, 10 MEDIA, 20 NAV, 40 TEL)}
(nbt_knob's decoder, src/android_auto/knob/ref/car/ccs_decoder.hpp). iDrive and nbt_knob both receive them. The
emulator's viewer instead posts its keys into HmiMain3D's own input queue ("keyboard HAL"), which nothing else sees.
Its sources already have a controller on MOST (native_controls.NativeCcsPeripheral, sent through mtp2most), with the
knob, push, BACK, OPTION and MENU. Imported by scripts/emulator.py's viewer start, this:
  - starts the run without the keyboard HAL, so the viewer's keys go through that controller (iDrive sends its knob
    configuration, C30, first; until then keys are refused, "controller_configured" in controller-events.jsonl);
  - adds the tilts and the other hard keys of the car's controller (MEDIA, NAV, TEL, COM);
  - adds "press:<key>" and "release:<key>" actions (a key held as long as the caller waits, e.g. a long BACK).
Nothing in the emulator's folder is changed: its modules are patched in memory.
"""
import native_controls
import run_hmi

TILTS = {"tilt_up": 1, "tilt_right": 2, "tilt_down": 4, "tilt_left": 8}
HARD_KEYS = {"com": (0, 0x08), "media": (0, 0x10), "nav": (0, 0x20), "tel": (0, 0x40)}

_run = run_hmi.run


def _run_without_hal(*args, **kwargs):
    kwargs["keyboard_hal"] = False
    return _run(*args, **kwargs)


Peripheral = native_controls.NativeCcsPeripheral
_press, _release = Peripheral.press, Peripheral.release


def _tilt(self, name, down):
    with self._lock:
        cfg = self._configured()
        if down == (name in self.pressed):
            return []
        (self.pressed.add if down else self.pressed.discard)(name)
        payload = bytes((1, 29, cfg.handle, 1 if down else 0, TILTS[name] if down else 0, 0x1D, 0))
        return [self._status(0xE5, 1, 0xC20, payload)]


def _press_key(self, name):
    return _tilt(self, name, True) if name in TILTS else _press(self, name)


def _release_key(self, name):
    return _tilt(self, name, False) if name in TILTS else _release(self, name)


def _click(self, name):
    if name.startswith("press:"):
        return self.press(name[6:])
    if name.startswith("release:"):
        return self.release(name[8:])
    with self._lock:
        return self.press(name) + self.release(name)


def install():
    run_hmi.run = _run_without_hal
    Peripheral.BUTTONS = dict(Peripheral.BUTTONS, **HARD_KEYS)
    Peripheral.press, Peripheral.release, Peripheral.click = _press_key, _release_key, _click
