# hmi-plugin - libNbtAndroidAutoMain.so

The "CarPlay / Android Auto" app: an iDrive plugin (its place in iDrive is the XML's `applicationType`). It lives in a
slot, `NbtAndroidAutoRT/slot-a` or `slot-b`, and is loaded by the loader `libNbtAndroidAuto.so` (`apps/hmi-loader`:
which slot, the "unproven" mark, the USB stick).

The picture is not drawn by this page: nbt_decoder shows the car's video window in front of the HMI.

## Overview

- The main page is the hold state 13, iDrive's TerminalUI page type, always in full screen. The entry and the start at
  boot open it directly. The picture flag is cleared (`/fs/ram3/nbt-aa-hidden` removed): the page shows the picture
  while a session runs, else the connection status (from `/fs/ram3/nbt-aa-state`, written by native_service at least
  every 2 s) and "Press OPTION for ... Settings" under it. Its focus creates `/fs/ram3/nbt-aa-request` (native_service
  waits for it while "Connect automatically" is off).
- OPTION there opens iDrive's option panel with Settings (page 40), Advanced (42) and "Reset values" (44) behind it.
- Bringing Android Auto / CarPlay to the front moves iDrive to the inert hold state 13, where controller turns,
  pushes and tilts do nothing in iDrive (nbt_knob forwards them to the phone). It is the same idea as the NBT-AAD
  reference rhmiapp state 13 and iDrive's own ST_CarPlay state.
- In full screen iDrive gives the page the controller, so tilts and BACK stay on it (no re-holds after BACK or tilts).
- MENU, MEDIA, NAV, COM, MAP and OPTION leave the page the iDrive way: the picture hides, the session keeps running in
  the background, and the entry brings it back at once.
- "Reboot" (Advanced; page 33 asks, Yes leads to the inert page 34, No back to 42) reboots the head unit with
  `nbt_reset` (UDS `11 01` to the head unit's own diagnostic server).
- "Logging" (Advanced, page 56) switches persistent logging on or off and shows in grey what it has kept.
- Hold states 13..20 are nested. Loop guard: at most 10 hold events per minute (1 per second).
- There is no menu entry (applicationType CarSharing, application 16; ConnectedDrive is left alone). A long BACK and
  "Open when connected" open the hold state 13.

Checked in the car's libraries: `PluginApp::triggerEvent(unsigned)`, `updateModel(unsigned, TextID const&)`,
`TextID(unsigned)` = `ID(id, 0x28)` (libCoreFramework.A.so). `focusEvent` and `parentId` are known to HmiMain3D. The
PluginApp constructor, `addHandler(state, 1, ...)` focus events and `post()` follow the PNG pipeline experiment
(`experiments/png-pipeline/dynamic_image_plugin.cpp` in the attic branch).

## BACK

iDrive's BACK goes back in iDrive's history, also from the deepest hold level (the log shows "hold focus 0, level 7",
then "page left", never level 6), so it left Android Auto while the phone went back as well. nbt_knob writes the
`kLeave` flag on the driver's BACK while the picture is on screen. When the page is left within 2 s of it, the Checker
brings Android Auto back with one hold event.

## TerminalUI

The hold state 13 is a `<terminalUI>` state (iDrive's `CTerminalUIState`, the page type of the stock TerminalUIApp).
Its property 13 is `TERMINALUI_FULLSCREEN` (HmiMain3D `CTerminalUIState::setProperty`, 0x896338e in the car's build:
property id minus 11 indexes its jump table; 13 with a bool true calls `changeToFullscreeenView`, false calls
`changeToNormalView`). It is set on every focus of state 13. Its raAction 726 is what the state sends for the
controller events it takes (`onViewEvent`, `mapKeyCodeToA4AParam`); the plugin only counts and logs them.

In full screen the state also keeps MENU and BACK from iDrive (OPTION, COM, MEDIA, NAV and MAP still reach it). On MENU
and on a long BACK (a short one goes to the phone) nbt_knob writes `kTuiKey`. KeyWatch (every 100 ms while the hold
state has the focus) then sets the property back to false (`changeToNormalView`, so iDrive gets its keys again) and
answers with `kRekey`, on which nbt_knob sends that key to iDrive once more.

## Opening the page

`hold()` sends actionEvent 785, which performs combinedAction 727 = raAction 728 (logged) + hmiAction 729 to the hold
state 13, as if the driver had chosen the entry. HmiMain3D's `CActionEvent::perform` refuses only a plain hmiAction
and has no use counter. Focus events do not work as a way in: `CFocusEvent::perform` refuses each focus event from its
11th use on, iDrive often ignores every second one, and with the TerminalUI hold state in the app it ignores every
focus event until one of the app's pages has been opened.

## Status line of the hold state

iDrive covers the start of the line in full screen, so the status texts of model 761 have leading spaces: ids
`kHoldPadFirst` and up, in the order of `kHoldPadOf` (`make_aa_entry_resources.py`, `HOLD_STATUS`). Under it, on two
lines, model 762 "Press OPTION for" (XML) and model 763 "Settings." (XML, text 79) have the same leading spaces.

## Session stage

While native_service's state is a session being set up (connecting, starting, running) and `/fs/ram3/nbt-aa-step`
names a stage (not "ready"), label 1084 shows it in place of label 41, on two lines (1084, 1085; words wrapped at
`kStepWidth` characters, English only), with the same leading spaces. Otherwise label 41 shows the status and 1085
stays empty. native_service, nbt_carplay and oneplus_native write the file (`docs/FORK-CHANGES.md`); "ready" is written
when the first picture arrives. iDrive shows the end of a label that is too long for it: in the emulator a line of 34
characters lost its start, 31 did not; 30 leaves room for wide letters.

## Pages and settings

Checkboxes are raActions (`PluginApp::addHandler(action, delegate)`): the plugin flips the flag file and sets the
raBoolModel. Flags are read live by their users (native_service before every connection, nbt_knob on every BACK,
nbt_decoder every second); those marked * only apply after a reboot. The first number after a text is its label id and
the second the model id. Names in parentheses are flag files in `NbtAndroidAutoRT` (or the decoder option) that
the checkbox sets.

Settings, page 40:

- [x] Connect automatically when a device is plugged in (827 / model 790): no gate-on in the package. Unticked, the
  phone waits until the page is opened (`kRequest`).
- [x] Listen to CarPlay / Listen to Android Auto (828 / 791, its text by the phone, the only one): ticked while the
  main source is Android Auto's / CarPlay's (nbt_knob's `nbt-aa-source` against `nbt-aa-auxsource`). A click asks
  nbt_knob (`nbt-aa-listen`) for that source and play; greyed out without a session.
- [x] Resume playback when coming back (1110 / 1109, `resume-back-off`): nbt_knob resumes source and playback when
  returning to CarPlay / Android Auto if it was playing when the driver left.
- [x] Hold BACK button to open CarPlay / Android Auto (`hold-back-off`; also without a session).
- [ ] Display Trip / Vehicle overlay (`panel-at-start`; also switches on / off at once).

Advanced, page 42. The rows that open a page come first, then the checkboxes, Android Auto DPI and Reboot last. The
pages they open repeat the row's question in grey. A grey note ("* = after a reboot") is the last entry.

- Open when connected: Never / At startup / Always (selection page 46, `open-on-connect` "never" / "always"; at
  startup = no file, nbt_knob).
- [x] Resume playback when connected (`resume-off`, nbt_knob: our source and play at each session start).
- [x] Hold voice button for Siri / Android assistant (`voice-off`, nbt_knob).
- Audio gain: -24 .. +24 dB, a gauge (see `kGain`; `audio-gain` in dB; 0 = no file; live preview on scroll through
  changeAction 1111).
- [x] Show volume changes in CarPlay / Android Auto (`decoder.novolume`).
- Driver side: Automatic / Left / Right (page 48, `drive-side` "left" / "right", native_service).
- Color scheme: Automatic / Day / Night (page 49, `color-scheme` "day" / "night").
- Trip / Vehicle overlay position: Right / Left (page 51, `decoder.altoverlay` "left": nbt_decoder's trip box on that
  side, clear of the phone's navigation bar).
- [ ] Always mute audio when announcing navigation (`prompts-mute`: prompts always go over b8, muting CarPlay /
  Android Auto music instead of mixing and ducking it).
- [x] Play CarPlay audio without resampling (`audio-resample`: nbt_carplay's mix at the main output's 44.1 kHz, from
  the next session on).
- [ ] Use large Trip / Vehicle overlay (`decoder.panelsize` "full").
- [x] Use entire display width * (`split800`).
- [ ] Decode picture from device in software * (`decoder.sw`).
- [ ] Limit display rate to 30 FPS * (`decoder.30fps`: the phone is asked for 30 fps).
- [ ] Show frame rate overlay (`decoder.showfps`).
- [ ] Prefer rounded corners in CarPlay / Android Auto (`carplay.rounded`, from the next connection; it only changes
  CarPlay).
- [ ] Always keep telephone connected via Bluetooth * (`maintain-bt-on`, unticked by default: the CarPlay-only call
  mode and no natp shim, from the next boot; boot.sh).
- Forward to CarPlay / Android Auto: MEDIA, TEL (its text by the ticks; page 50): [ ] MEDIA opens current music app
  (`media-to-phone`), [ ] TEL opens Phone app when no telephone in iDrive (`tel-to-carplay`), [ ] NAV opens current
  navigation app (`nav-to-phone`). The key opens the phone's own app (nbt_knob; see `redirectJump`).
- Logging (page 56, see below), the last row before the checkboxes.
- [ ] Steering wheel button shows Favourites first (`favourites-first`: in the CarPlay-only call mode the PHONE key
  shows the iPhone's favourites first in the cluster; greyed out while Bluetooth is kept).
- [ ] BMW app in ... opens button 8 (`bmw-to-fav8`: the car's icon in CarPlay / Android Auto presses favourite 8
  instead of MENU).
- [x] Restore audio source when disconnected (`restore-source-off`).
- [ ] Hide CarPlay / Android Auto picture (debug) (`decoder.debuginteraction`: nbt_decoder keeps the picture hidden,
  so iDrive's behaviour on the app's pages can be watched).
- Android Auto DPI: 100 .. 200, a gauge (see `kDpi`; `interface-dpi`; boot.sh's DPI = no file; a change reconnects a
  running Android Auto session).
- Reset, page 44: Yes / No (removes every flag and selection file, then both go back to page 42).
- Reboot (pages 33 / 34).

About, page 52: in grey the name, the copyright, the link and the licence, then each slot's version with the one in use
marked (raDataModels, `aboutModels`), then one button, "Reboot and use slot B" (A when B is in use). Page 53 asks, Yes
leads to page 34 as Reboot does; the slot file is written and that slot's mark cleared only when the reboot starts
(`sysGoFocus`). The button is greyed out while that slot is empty.

## Slot and settings folder

The loader writes the running slot to `/fs/ram3/nbt-aa-slot-info` (`running=a`). boot.sh, nbt_reset and the other
programs of this version are in that slot's folder; the settings stay in `kPkgDir`, shared by both slots. When the
plugin was not loaded from a slot (no such line), `kPkgDir` itself is used.

## PluginApp ABI notes

- `Parcel` (libCoreFramework): 0x14 bytes `{data, size, capacity, allocator, position}` (`Parcel()` at 0xbd46).
  `Parcel(bool)` is used only for `setProperty`; those parcels are created once and kept (no exported destructor).
  A Parcel holds its values big-endian, without tags (`readInt32` at 0xc02e).
- `TextID(unsigned)` is `ID(id, 0x28)`: `{u32 id, u32 type}`, trivially destructible.
- `addHandler(action, delegate)` is an raAction's handler: the command map that `PluginApp::invokeCommand(action id,
  parcel)` calls (libAppFramework.A.so).
- `updateModel(unsigned, const char*)` sets an raDataModel's text, as BMW's own pages fill labels such as "BT Name:".
- `start()` takes state 0/4 to 1 and starts `PluginAppHandler` (the queue of `post()`ed runnables is served from
  then on); the HMI calls it only when the page is first opened.
- `stop()` deactivates if active, finalizes, stops `PluginAppHandler`, waits for its semaphore and unregisters from
  the dispatcher. `~PluginApp` only calls `deactivate()` in state 2 and skips `stop()`.
- `setProperty(component, property id, value)`: RHMI property ids 1 enabled, 2 selectable, 3 visible (as in
  BimmerGestalt's RHMIProperty).
