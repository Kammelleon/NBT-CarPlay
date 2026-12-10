# apps/knob

The `nbt_knob` program and its helpers: the rotary knob and button input, the instrument cluster and the Bluetooth
audio and phone parts of the head unit.

## Cluster lists (kombi_list.hpp)

The instrument cluster is the MOST function block CA "KombiMiscFkts", instance 00, device 0101. iDrive's HMI sends it
the steering wheel's phone list, the call screens, the radio's station list and the track skip list. The layouts are
read from the HMI's encoders (CStbKombiMiscFkts: CKIListInfo, CKIListContent, CKIListPosition) and match the HMI's
messages byte for byte in a trace taken with `nbt_knob --trace --notify CA`. A list sent from our own MOST device is
shown by the cluster exactly like the HMI's.

One list is three Status messages to the cluster, in the HMI's order, with a new list id for every new content.

C02 KIListContent (transmission type 1): `00 00 00`, the rows, an end row.

- Row: `[tag u16, 1-based][list id][content type][text format 1][text format 2][text][symbol]`.
- Content type: 01 station-list row, 02 text row, 03 symbol-only row (the skip list's arrows).
- Text format 1: 00 selectable, 01 an information line. Text format 2: 01 (02 on the skip list's top row).
- Text: `00`, UTF-16BE, `00 00`. The HMI cuts its texts at 25 characters.
- Symbol: 00 none, 01 previous, 02 next.
- End row: `ff ff [list id] ff ff ff 00 00 00 ff`.

C03 KIListPosition: `[list id][rows u16][active row u16, 0 none][focus row u16, 0 none]`. The active row is the
station list's mark (the station playing). The HMI marks a new one with two messages: active 0, then the new row.

C01 KIListInfo (14 bytes): `[list id][format][phone][signal u16][00 x6][e3][e4][e5]`.

- Format: 01 station list, 03 media information / track skip, 08 phone list, 09 call screen, 00 closed.
- Phone: 01 with a connected phone (the cluster then shows its signal bars), signal is its strength.
- e3: 03 a selection list, 04 a short information / action list.
- e4: a variant. Call screen: 03 dialling, 02 incoming, 01 ended. Track skip: 04. Otherwise 01.
- e5: 02 telephone, 03 entertainment (the symbol top left).

Closing a list: an empty C02, a C03 of zeros and a C01 with format 00 (the signal stays), each with a new list id.

## Log time stamp (log_stamp.hpp)

The time in front of every log line is the time since the head unit started (CLOCK_MONOTONIC). It is written like the
CarPlay session log writes it (seconds in five digits, then milliseconds), so a key press can be put next to a line of
the session log. One line may be built by several calls, so the time is written only where a line begins. Only the
text in front of a line changes. With `g_stamp = false` the output is exactly what printf would print.

## nbt_knob: what it does

`nbt_knob` turns iDrive controller events into Android Auto key events. It is observe-only: it registers one DSI client
on the MOST server and receives copies of the controller's status messages (FBlock 0xE5). Nothing is sent to the
controller or to any other function block (the exception is the hard key for the HMI plugin, below), so the HMI keeps
receiving every event. The MOST/DSI client and the decoder are the NBT-AAD reference code (`platform/most-dsi`,
PolyForm Noncommercial, notices kept), adapted to this unit: `libsys_dsi_colibry.so.3`,
`MOSTSubSystemIntel.DSYSMOSTServer` 4.4.

Usage:

    nbt_knob --probe                        dlopen the DSI library and resolve its symbols (no connection)
    nbt_knob [--seconds N] [--fifo PATH]    observe and forward (default FIFO /fs/ram3/nbt-aa-native/input.fifo)

Environment: `NBT_MOST_ROLE`, `NBT_MOST_MAJOR`, `NBT_MOST_MINOR`, `NBT_DSI_LIB`, `NBT_KNOB_INST`, `NBT_KNOB_CCS_INST`,
`NBT_KNOB_INVERT=1`, `NBT_KEY_<MENU|BACK|OPTIONS|COM|MEDIA|NAV|MAP>=keycode` (0 keeps the key for iDrive).

### Key mapping

| Controller event | Android Auto event |
| --- | --- |
| turn | rotary (keycode 65536, delta): focus forward or back |
| tilt up, down, left, right | DPAD_UP, DPAD_DOWN, DPAD_LEFT, DPAD_RIGHT (19 to 22) |
| push | DPAD_CENTER (23) |
| BACK key | BACK (4) |
| MENU, OPTION, COM, MEDIA, NAV, MAP | not forwarded; they stay with iDrive and leave the Android Auto page |

Each event is one text line written to the FIFO the Android Auto session reads:
`R <keycode> <delta>` for the rotary or `K <keycode> <1 down|0 up>` for a key. While `/fs/ram3/nbt-aa-hidden` exists
(the Android Auto page is not on screen) presses are not forwarded; releases always are, so the phone never keeps a key
held down.

NAV is iDrive's alone, like MENU: it acts on the press, so a long press cannot be ours. A long BACK brings the picture
up ("Hold BACK to show"). The setting "Show info overlay" (also in OPTION's panel) shows or hides the overlay.

### Hold state and the controller protocol

The hold state is iDrive's TerminalUI page in full screen. iDrive gives that page the controller, so tilts and BACK no
longer move iDrive and nothing is sent to the HMI to keep it on the page. The program still sends a hard key to the
HMI for the HMI plugin (NAV after the parking assistant).

This controller speaks the older CCS protocol: E5/01 fkt C20 from 3002 to 2025, one event per message, byte 2 is the
message counter. Our hard key messages copy the controller's addresses and continue its counter. Only C20 controllers
are supported (C46/C47 ones are not).

How iDrive (HmiMain3D, `CHmiCCSController::onCCSPushButton`) treats a C20: the counter is not checked for sequence. A
C20 is dropped when its counter is ff or when the controller is not "alive" yet (no message since the HMI started);
either case marks it alive and makes iDrive send the rotary encoder configuration again. Other drops: sender and
receiver not 01 and 1D, HMI power state not 3 to 5, key state unchanged (a press while pressed). `nbt_knob` asks the
controller for its counter at start (a Get of E5/01 fkt C20 to 3002 from our own device) only to learn whether the
controller has sent anything yet; the answer ff means nothing since boot. A hard key with counter ff and status 3 (no
change) is dropped by iDrive and makes it mark the controller alive.

Our own C20 (MENU or BACK for the HMI plugin) comes back with our own device as its source. While such a message can
still come back, a C20 does not change the controller's addresses or counter.

A key event counts as the driver's only when it comes from the controller. The controller is found by the source and
protocol of its knob turns: C10 is the older CCS protocol with keys in C20, C46 is CCS35up with keys in C47 and C4F.
A key from our own device, or the very key we sent within 1 s, is our own. Every other key within 1 s of one of ours is
the driver's. Over CarPlay, 1 to 3 s after NAV a "MAP" key (TEL on this controller) arrived that nobody pressed; every
hard key's message is therefore written to the log.

### Steering wheel roller

MOST FBlock 0x15 instance 02, op Status, source 3002, one byte per message. Every message arrives twice, once per HMI
receiver.

| Function | Meaning |
| --- | --- |
| C30 | 0x80 one step up, 0x7e one step down, 0x7f no step (also sent with every press) |
| C31 | 01 pressed, 00 released |

The first C30 after `nbt_knob` starts is a status report, not a turn: it is taken as the baseline only. Only 0x80 and
0x7e count as one step. The raw value is logged.

Media keys: up is NEXT (87), down is PREVIOUS (88), push is PLAY_PAUSE (85), as the cluster's track list shows them
(next on top). They are sent also while the Android Auto page is not on screen; iDrive still gets the roller too.
Override or switch off with `NBT_WHEEL_UP`, `NBT_WHEEL_DOWN`, `NBT_WHEEL_PUSH` (keycode, 0 = off).

The roller is forwarded only while the audio source is AUX (the phone's audio). On Bluetooth or radio it is left to
iDrive alone. The source comes from the C03 status described below; a still unknown source counts as AUX.
`NBT_WHEEL_AUX_ONLY=0` always forwards.

Phone list: the steering wheel's phone button is 15/02 fkt 400 (01 pressed, 00 released). Nothing on MOST marks the
list closing, so after the phone button the roller stays with iDrive until it has been still for `NBT_LIST_HOLD_S`
seconds (default 4, the list's own timeout; every step inside the list restarts the time). 0 = off.

### Phone session start

Each session `native_service` starts (`session=N` in `/fs/ram3/nbt-aa-state`, once it says `state=running`) is taken
once. The number taken is kept in the session-done file, so a restarted `nbt_knob` does not take the same session twice.

- "Open when connected" (Advanced, `open-on-connect` in the package: `never`, `always`; none means "At startup", the
  first session of the boot): a show request. The file `/fs/ram3/nbt-aa-show` makes the HMI plugin bring the picture to
  the front with its focus event, also while another screen is in front. It is not made with "Connect automatically"
  unticked (`gate-on`): that session only started because the driver opened our page, which is on screen already.
- "Resume playback when connected" (Advanced, ticked unless `resume-off`): the car's source goes to the phone's and the
  phone plays, exactly what "Play audio from ..." does (never a pause). Not while a call is up, either iDrive's
  (`nbt-aa-call`) or the iPhone's own.
- `NBT_AUX_FAVORITE` (off by default): presses favourite button 1 to 8. `NBT_AA_FAVORITE=0` switches the show request off.

The favourite keypad is FBlock 15 instance 0C fkt C02 op Status, from 3002 to the HMI, 8 bytes, one per button
(byte N-1): 02, then 01 after about 110 ms, then 00 after about 60 ms. The HMI's address is the destination of the
controller's periodic E5/0F C06 (every 2 s). A favourite can also hold a phone number, so it is off by default.

### Pause on source change

On every source switch 100E sends FBlock 03 inst 00 fkt C03 op Status to the HMI (and to 2011 and 2038): first `00 00`
(2 bytes, the old source off), then 5 bytes with the new source in byte 3. BB is AUX, C7 is Bluetooth audio, 01 is radio.

When the source leaves AUX while Android Auto runs, `nbt_knob` sends PLAY_PAUSE (85) to the phone. When it comes back to
AUX and that pause was ours, it sends PLAY_PAUSE again. MEDIA_PAUSE (127) and MEDIA_PLAY (126) are not used: after a 127
the phone dropped the session and reconnected, while 85 is the key the steering wheel push sends without trouble.
85 toggles, so music that was already paused would start (unheard) and be paused again on return. The key therefore
goes out only while the phone reports "playing": the session writes the phone's media state to `/fs/ram3/nbt-aa-media`
(2 playing, 3 paused; see `plugins/android-auto/patches/nbt-aad-aa_session-media-state.patch`). No file means unknown,
and the key goes out as before.

Current source at start: a Get of 03/00 C03 is refused (Error 05). A notification registration with 100E (03/00 fkt 001
Set `{01, our device id, 0C 03}`) is answered at once with the current C03 status, and later switches come as well.
`nbt_knob` registers whenever its MOST link comes up and clears the registration (`02 ...`) when it ends normally.

Source switch: 03/00 fkt 053 op StartResultAck to 100E, data `{handle hi, handle lo, source hi, source lo}`. `00 10 00 bb`
switches the car to AUX (C03 to the HMI, then ResultAck `00 10`). With 2 or 3 bytes 100E answers ErrorAck `06 01`
(parameter 1 wrong). The HMI page does not change, the picture stays.

Play to AUX: when the phone's media state changes to playing (2) while a session runs and the known source is not AUX,
`nbt_knob` switches the source to AUX. Only the change counts (session start with autoplay, play on the phone, the wheel
or in Android Auto), so leaving AUX while music plays is not undone. `NBT_PLAY_AUX=0` switches it off.
`NBT_AUX_SOURCE` is the source byte of AUX (hex, default BB), `NBT_AUX_PAUSE=0` switches the pause off,
`NBT_AUX_RESUME=0` pauses only.

With Android Auto sound in the car (`aa_media_out`) the native service sets `NBT_AUX_SOURCE=f3` (io-amp input
`input_multich_0`) and `NBT_AUX_OPENS_AA=1`; everything above that says AUX then means f3, and iDrive's own AUX stays
factory. Without it (file `media-jack`) the Android Auto source is AUX. With the source f6 (io-amp input
`input_stereo_1`) the variable is `NBT_AUX_OPENS_AA=0`.

### Radio panel skip keys

The radio panel's skip keys are 15/0C fkt C07, one byte: 02 while the next key is held, 01 for the previous key, 00
released. One press arrives once per HMI receiver and stays 02 while held, so a key counts on the change to 02 or 01
only. They are sent to the phone as the roller's keys. Every change is logged with its raw value.

### Phone button and the CarPlay-only call mode

The steering wheel's phone button is 15/02 fkt 400 (01 pressed, 00 released, one copy per HMI receiver). It is sent as
KEYCODE_HEADSETHOOK (79), which answers or ends a call over CarPlay's telephony HID (over iDrive's Bluetooth that took
much longer). Android Auto drops 79 (`allowed_key`). iDrive still gets the button.

In the CarPlay-only call mode the iPhone is never the car's phone: no phone is connected to the car's telephone. The
first copy of a press counts. iDrive, without a phone of its own, jumps to its (empty) Telephone menu or its Bluetooth
connections page, also with CarPlay hidden. The HMI plugin brings CarPlay back (`/fs/ram3/nbt-aa-phone-back`: MENU, then
the hold, as after iDrive's call screens). The file holds a code for the plugin:

| Code | Situation | Plugin action |
| --- | --- | --- |
| 2 | call only over CarPlay, Telephone menu opened | go back to CarPlay (the plugin watches for iDrive's jump) |
| 5 | no call, CarPlay in front, cluster phone list opened | take iDrive's jump to its Telephone menu off (BACK) |
| 6 | during the iPhone's call | the plugin's call screen state takes iDrive's jump off |
| empty | call only over CarPlay, Bluetooth page opened | go back to CarPlay |

During the iPhone's call the button answers or ends the call over CarPlay (`cp_input.c`) and the roller is not kept for
iDrive's phone list. With no call, the PHONE key opens the cluster's phone list (recent calls, favourites) on the
release, and the hook key does not go to the iPhone. The list opens on the release because on the press it appeared
about 100 ms before the HMI's "Connect telephone", which is sent on the release, and the cluster then showed the HMI's.

The roller's push: 01 pressed, 00 released, 3.4 s apart when held, and the roller reports 7f once a second meanwhile.
A short push counts on the release. A push held for `NBT_PUSH_LONG_MS` (default 700) is a long push; its release does
nothing then.
