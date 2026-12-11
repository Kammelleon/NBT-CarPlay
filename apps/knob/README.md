# apps/knob

The `nbt_knob` program and its helpers: the rotary knob and button input, the instrument cluster and the Bluetooth
audio and phone parts of the head unit.

## Cluster lists (core/knob/kombi_list.hpp)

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

## Log time stamp (core/knob/log_stamp.hpp, core/knob/log_stamp.cpp)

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

During the iPhone's call the button answers or ends the call over CarPlay (`plugins/carplay/input/input.c`) and the roller is not kept for
iDrive's phone list. With no call, the PHONE key opens the cluster's phone list (recent calls, favourites) on the
release, and the hook key does not go to the iPhone. The list opens on the release because on the press it appeared
about 100 ms before the HMI's "Connect telephone", which is sent on the release, and the cluster then showed the HMI's.

The roller's push: 01 pressed, 00 released, 3.4 s apart when held, and the roller reports 7f once a second meanwhile.
A short push counts on the release. A push held for `NBT_PUSH_LONG_MS` (default 700) is a long push; its release does
nothing then.

### Connections to the source master 100E

Our commands to 100E are ConnectionMaster messages (FBlock 03 inst 00, op 6 StartResultAck): fkt 053 builds a
high-sync connection, fkt 054 removes it, data `{handle hi, handle lo, connection hi, connection lo}`. Handles below
0x0100 are the HMI's, so ours start there. 100E answers with ResultAck (D) or ErrorAck (9; `06 nn` means parameter nn
is wrong, 42 not available).

Our own source f3 shares the io-amp input `input_multich_0` with Music Collection (HDD), CD and USB, so the sound writer
opens `input_multich_0` only while f3 is active or the "out wanted" file exists. Asking for f3 touches that file, waits
for the "out open" file (3 s at most) before sending 053, and clears the want file once C03 confirms f3, f3 is left, or
the wait times out.

### Prompts and the Google Assistant while another source plays

The session writes Android Auto prompts that come while the main source is not Android Auto's into the io-amp input
`input_stereo_3` and creates the prompt request file. `nbt_knob` then builds connection b8 (the "browser" connection: it
interrupts, mutes the main source and plays `input_stereo_3`), writes the prompt-ready file when 100E has built it, and
removes the connection (054) when the request file is gone. The current main source is written to the source file for
the session's prompt routing. `NBT_PROMPT_CONN` changes the connection (0 = off).

The Google Assistant is handled the same way: from the start to the stop of the phone's voice session (the session
creates and removes the voice file; `aa_mic` creates the mic-open file while the microphone is open), while another
source plays (radio, Bluetooth, ...), b8 is built. The main source is muted, so the Assistant hears the driver and its
answer is heard, however long listening, thinking and answering take. Not on Android Auto's own source: the phone
handles its music.

### Bluetooth audio for the iPhone while CarPlay runs

After a call over the NBT's Bluetooth the iPhone may play music to the NBT's Bluetooth audio (A2DP) instead of CarPlay.
The iPhone asks for the change itself with its AirPlay command `disableBluetooth {deviceID: its Bluetooth address}`.

iDrive's device configuration ("Audio" unticked or ticked) is the message HMI to the Bluetooth unit, FBlock 54
(Connectivity's BTDCustomerSelection) inst 00 fkt C13 op 6 StartResultAck, data `{handle hi, handle lo, address (6),
selection}`. Selection bits: 01 telephone, 02 audio, 04 data services, 10 additional telephone. 01 is "Audio off" and
03 "on". The unit answers ResultAck (D) `{handle}` and the phone reconnects (its telephone too, in a few seconds). It is
iDrive's own setting, kept by Connectivity.

A selection the phone already has is not answered at all. Once the unit has been heard since the start, three
unanswered or refused requests therefore count as "already so". Before that (at a start the FBlock may not be up) "Audio
on" is tried every 5 s until it is answered or the unit is heard; "Audio off" gives up after a minute.

`nbt_carplay` writes the off file (the address) on `disableBluetooth`, `native_service` removes it when the session ends.
While it exists, Audio is off for that address; when it goes, Audio is on again at once. The restore file (flash) keeps
the address while Audio may be off. It is written only when `nbt_knob` turns Audio off (not when the phone has that
selection already) and removed when Audio is on again. A restore file left over at a start (the NBT went down during a
session) means Audio on at once; a CarPlay session that comes later turns it off again.
`NBT_BT_AUDIO=0` switches it off; `NBT_BT_SEL_OFF` and `NBT_BT_SEL_ON` (hex) are the two selections.

The Bluetooth unit's MOST address is not fixed: it is 204B on some boots and 204C on others, and other head unit
devices shift too. It is learned from the traffic: a message on 54/00 with a server answer (status or result, op C or D;
an error does not count, any device without 54 may send one) comes from the unit, also when it answers iDrive. Until
then 204C is assumed. If nothing is heard 5 s after the start, one Get of BD_Address goes to 2040 to 205F (read only);
the one that answers is the unit.

The selection to go back to is the phone's own, not always 03. The unit's device list (54/00 fkt C10) carries each
device's FunctionalSupport, a big-endian word at the device's address + 10 (taken from third-party notes on the
decompiled Connectivity; the offset is unverified), whose bits are the selection's. The last list the unit sent (to
anyone) is kept. When Audio goes off, the phone's bits from it (if they are there and make sense) are kept with the
address in the restore file and set again afterwards; otherwise `NBT_BT_SEL_ON` is used. Every list is logged (length,
the phone's record).

iDrive saves its settings when it goes to sleep, usually during a CarPlay session (a hard reset saves nothing changed
since the last sleep). Our changes reach those settings, so a selection taken back from the device list could be one of
ours left over. The user file (flash) therefore keeps the selection the driver chose for the CarPlay phone: the HMI's own
BTDCustomerSelection request on 54/00 (iDrive's device menu; ours never go there), or 03 (telephone and audio) when
`nbt_knob` first changes that phone and none was seen. Every give-back is to that selection. At every start, in both
modes, that selection is set again (CarPlay-only mode after 1 min as the leftover, "Maintain Bluetooth" after 20 s,
after the car's own connecting), unless a phone is the car's telephone by then. After every give-back (a session's end,
a start's) the phone is connected (BTDConnectAs, its telephone and audio bits) when no phone is the car's telephone 5 s
later. A CarPlay session that comes drops it again.

#### "Maintain Bluetooth" unticked (the CarPlay-only call mode)

The selection during the session is 00 (telephone and audio unticked) instead of 01, so the car builds no Bluetooth call
for the iPhone and its calls come only over CarPlay (the ring and call paths). Afterwards the phone's own selection
comes back as above. The unit takes 00 ("done"), but the iPhone stays connected. So the phone is also disconnected while
the session runs, the way iDrive's own device menu does it: its Bluetooth proxy (HmiMain3D) registers BTDConnectAs as
54/00 fkt C11 and BTDDisconnectAs as C12, next to BTDCustomerSelection C13. Both take StartResultAck `{handle (2),
address (6), profiles (1)}` with profiles 1, 2 or 3 (01 telephone, 02 audio, as in the selection); the unit answers
ResultAck `{handle, address, profiles}`. After the selection 00 comes BTDDisconnectAs 03; after the phone's own
selection is back, BTDConnectAs with its telephone and audio bits. One request at a time, three tries 3 s apart, then it
is given up (and logged). Whether the iPhone then stays disconnected, or connects again by itself, is not established.

The disconnect goes out together with the selection 00 (answered for this session) and is tried every 5 s until the
unit answers, 3 minutes at most. Right after a boot the unit may answer nothing for over a minute.

The mode for a boot is the file `/fs/ram3/nbt-cp-bt-mode` with `off` (written by `boot.sh` from "Maintain Bluetooth").

The car's own Bluetooth address (54/00 fkt 201 BD_Address, a property of the unit that HmiMain3D's Bluetooth proxy
registers as CBD_Address) is written to the own-address file for `nbt_carplay`, which adds it to `/info`'s
`bluetoothIDs`. Without it the iPhone knows only the bridge board's address as this CarPlay car's, so the car's own
Bluetooth looks like another device and the iPhone stays connected to it. CarPlay's `/info` can come before the unit
answers, so the address is also kept in the package (`bt-own-addr`, rewritten only when it differs); `nbt_carplay`
reads the RAM file, else this one.

With Audio left off at a start of this mode, a restore file may be left over from a drive that ended during CarPlay.
Giving the iPhone back to the car's Bluetooth at once (Audio on, then BTDConnectAs) while wireless CarPlay is still
coming up (it waits for the bridge board) makes the iPhone refuse the board's iAP2 channel over and over (RFCOMM
connection refused), and CarPlay stays away until the next NBT restart. So at such a start Audio on waits: a CarPlay
session that comes keeps it off and gives it back when it ends; with none within 1 min it is given back then, unless a
phone is the car's telephone by then (the driver connected one in iDrive, maybe with other settings). That is asked from
the car's telephone (PhoneConnectionStatus); any connected phone leaves everything as it is (the leftover is dropped,
nothing sent).

### Siri over CarPlay: the noise-reduced microphone

Source: third-party notes on the decompiled NBT, not verified on the car. handsfreed's DSI interface
DSCPSpeechHandsfreeAudio (Nuance_ATP_Audio_Service 1.0) has request 3 AddAmxAudioScenario(string) and request 4
RemoveAmxAudioScenario(string), answered by 0x80000003 and 0x80000004 `{u32 result, 0 = OK}`. With the scenario
`AmxServerRecognition` natp captures the microphones and outputs them noise reduced (no echo cancelling) on
`/output_mono_MIC_Prepro`, 44.1 kHz mono. This is the official interface; nothing is replaced.

`nbt_carplay` writes the "siri mic wanted" file while Siri's microphone (not a call's) is open. `nbt_knob` adds the
scenario and writes the "siri mic ok" file when handsfreed accepts it, and `nbt_carplay` then captures MIC_Prepro instead
of the raw microphones. Whether handsfreed takes and answers these requests (for Siri and for the call mode's
AmxHandsfree_NAD) is not established. `NBT_SIRI_PREPRO=0` switches it off.

The scenario is never added while a telephone connection is in 100E's table: the capture bus serves one reader, so natp's
call would lose its microphone, and the scenario also writes `input_stereo_4` channel 2, which the car's own ring player
needs. When such a connection appears the scenario is removed at once. The connections (from a third-party knowledge
base of car tables): Bluetooth ring 093 and second phone 163, Bluetooth call 090 and 160, eCall 015, telematics 048 and
065, voice interaction 1e0, 1e6 and 1ec. The scenario is also never added while the iPhone reports a call (from ringing
or dialling on), and removed as soon as it does, before 093 or 090 appear.

### The iPhone's call state

`nbt_carplay` writes the iPhone's call state from iAP2 (from ringing or dialling to the end, over CarPlay or Bluetooth).
`nbt_knob` sends no play on its own while the iPhone has a call (the back-on-AUX resume, the voice resume, the listen
play and the call resume all ask first); the driver's own keys are not touched. In the CarPlay-only call mode a call
whose path failed plays in CarPlay's media mix, so the source goes to CarPlay's for it; without the check the resume
sends PLAY_PAUSE there and the iPhone starts its music in the middle of the call. Music that played before an iPhone
call comes back after it through `nbt_carplay` (`plugins/carplay/audio/audio.c`).

### Redirect buttons to the phone

"Redirect these buttons to CarPlay / Android Auto" (Advanced, its page: MEDIA, TEL, NAV; the files `media-to-phone`,
`tel-to-carplay`, `nav-to-phone`). With a session the key opens the phone's own app at once:

- Android Auto: its keys MEDIA 65537, TEL 65540, NAV 65538 (declared in the DHU template's `keycodes_supported`;
  `aa_video_capture` lets them through) open its media app, dialer and navigation.
- CarPlay: TEL opens the Phone app (`/fs/ram3/nbt-cp-ui`, `plugins/carplay/calls/calls.c`). NAV and MEDIA use the same keys, which
  `nbt_carplay` turns into requestUI `maps:` and `music:` (`plugins/carplay/input/input.c`; `carplay.nav-url` and `carplay.media-url`
  replace them).

iDrive gets its own copy of the key and jumps to its own screen (0.06 to 0.21 s for all three on the emulator, about
1.3 s for NAV in the car). The jump is undone with BACK, so it does not stay in iDrive's history:

- Our page on screen: the plugin sends BACK as soon as our page loses the focus (the redirect file, at most 3 s old).
  The file holds `<key> front|hidden`.
- Our page not on screen: `redirectIfNeeded` (main thread) waits up to 0.4 s for iDrive's screen to change (see "iDrive's
  current screen"), then sends BACK (back to where the driver was) and the show request. If there is no change by then (a
  slow jump, or no screen information) the show request goes out at once and a later jump is the first case.

The TEL key ("TEL to CarPlay when BT off" ticked) or the PHONE key without a call, in the CarPlay-only call mode with
CarPlay running, opens CarPlay's Phone app instead of iDrive's Telephone menu, which has no phone here. `nbt_carplay`
asks the iPhone (`/fs/ram3/nbt-cp-ui`, `plugins/carplay/calls/calls.c`); iDrive still jumps to its Telephone menu and the plugin takes it off
again (`nbt-aa-phone-back`): with CarPlay in front code 5 and BACK as soon as our page loses the focus (iDrive's history
goes straight back to CarPlay); hidden, code 3, MENU, then the show request.

### iDrive's current screen

HmiMain3D's HMIControl (FBlock CF) GraphicalContext (fkt 200) status is `{u8 0, u8, u16 state, ...}`; the main menu is
858 and our page 65535 (emulator). `nbt_knob` sends one notification registration and one Get once the link is up and
HMIControl's address is known (the MOST server's registry: the entry for FBlock CF on our device, else the first).

### CarPlay-only call mode: the car's own ring and call connections

With "Maintain Bluetooth" unticked, `nbt_carplay` plays the iPhone's calls the car's own way (`docs/CARPLAY.md`), after a
third-party knowledge base (its sections 3, 4 and 7). `nbt_carplay` opens the streams; the audio manager's focus (and,
for the call, natp's scenario) is ours to ask for over DSI: DMMAudioManagement / AudioManagement 1.0. Every request's
payload is the pair `{u32 source, u32 sink}` (little endian): ring `(0x80, 0x01)` gives connection 093, call
`(0x15, 0x01)` gives 090.

- Up: register the info ids 0x80000000 to 0x80000007 with a fresh registration id, request 5 RegisterResponses, 2
  RequestFocus, wait for info 0x80000003 StartAudio (3 s), 4 MakeAudible, wait for 0x80000004 SetAudible (3 s).
  0x80000007 ErrorAudio means failed.
- Down: 3 ReleaseFocus, wait for 0x80000006 StopAudio (1.5 s, logged only), 8 UnregisterResponses.

How the registration id goes with a message is not documented. It is taken as the DSI stream's last argument
(`DsiClient::sendStream`; 0 everywhere else). `NBT_AM_REG=payload` appends it to the pair instead, `NBT_AM_REG=none`
leaves it out (plain setNotification, the pair only). Every answer is logged.

`nbt_carplay` to us: the "tel want" file, one line `<ring | scenario | call> <counter>`, rewritten every second while it
wants it (a counter not moving for 3 s means `nbt_carplay` is gone and everything is released). Us to `nbt_carplay`: the
"tel have" file, one line `<what> <waiting | ok | failed> <the want's counter>` or `none <counter>`. After a failure
nothing is asked again until the line changes. Our own 093 and 090 (from our focus request until the connection leaves
the table after our release) are no call of the car's own: not in callState (`/fs/ram3/nbt-aa-call`), not "interrupting".

Safety rules (each from a car session of the knowledge base):

- A client that dies keeps its focus (the radio stays muted until something releases it). Before every focus or scenario
  request the "tel held" file lists what is held or asked for (`focus 0x80`, `focus 0x15`, `scenario AmxHandsfree_NAD`).
  At the next start whatever it lists is released or removed (any client may release a focus), then the file goes. It is
  in RAM: a reboot takes everything down anyway.
- The foreign guard: a telephone connection of someone else in 100E's table (the connections above; our own 093 and 090
  excepted) brings everything down at once and nothing goes up while it lasts. The "tel foreign" file holds its id for
  `nbt_carplay` (its plan goes down too) and the "tel have" file says `blocked`.
- The kill switch is `NBT_CP_TEL=0`.

The same DSI client asks for the call mode's scenario `AmxHandsfree_NAD`. The answers (0x80000003 add, 0x80000004 remove)
name no scenario, so each goes to the oldest request of its kind still unanswered.

### Voice dialog and calls over Android Auto music

A short press of the steering wheel's voice button starts the car's own voice dialog, which mutes the music; the phone
would keep playing into the mute. While Android Auto's source plays and the phone plays, the short press pauses the phone
(PLAY_PAUSE). The phone plays again when the dialog is over: when Android Auto's source, muted by the dialog's
interrupting connection (state 04 in the 100E table), plays again (state 00). If the source is not muted within 4 s of
the press, the dialog did not take the sound and the phone plays again then. Leaving Android Auto's source in the
meantime drops the resume. A long press is the Google Assistant (CcsInput, `NBT_PTT_ASSISTANT`): nothing here.

A call does not mute Android Auto's source with state 04. It adds connection 090 to the 100E table (`00 f6 01 00 90 01`,
later `00 f6 00 00 90 00`). While 090 (or 093, the second phone's, a guess) is in the table, the phone is paused if it
played on Android Auto's source, and it plays again when the call connection is gone. `NBT_CALL_PAUSE=0` switches it
off. Ringing and talking need not be one unbroken connection 090, so the call ends only once the table has had no call
connection and no other interrupting connection (not a main source, not our b8) for 2 s. The `[Source]` table lines in
the log show what the car did.

With CarPlay the iPhone's own calls are left to the iPhone (it pauses and resumes its music itself); only another
phone's call on the car's telephone pauses CarPlay's music. Which one it is, is decided from the iPhone's call state
1.5 s after the call connection came; then the explicit Pause (127, media HID 2) and later Play (126) are sent.

### Main audio sources

The main sources are the connection IDs of category 01 in HmiMain3D's connection table. The C03 table can list more
than one connection: an interrupting one (traffic news, a prompt, the browser b8) sits next to the main source and mutes
it. The source is the first main-source entry; none is -2. CD/DVD without a disc leaves the table empty (`00 00`), so
Android Auto music then has no connection while `nbt_knob` would still believe in F6. The table is `{00 00}` and then
per connection `{id hi, id lo, state}`; state 00 is playing, 04 muted by an interrupting connection.

### The car's telephone: is a phone connected to it?

"No 093 / 090 yet" does not show that a call is only over CarPlay: a call made from CarPlay by an iPhone that is also the
car's Bluetooth telephone has none for its first seconds either. The car's telephone itself says whether a phone is
connected: HmiMain3D's CPxyTelephone, FBlock 50 (base constructor 0x50, inst), at 204E (50/02 answers from 204E, iDrive
gets its statuses there), function 700 PhoneConnectionStatus, one byte (01 with the iPhone connected over Bluetooth;
00 is taken as none, not checked). The telephone unit's address is learned like the Bluetooth unit's, 204E until a
server message on 50/xx.

When the iPhone reports a call, `nbt_knob` asks (Get) instances 01 and 02: any non-zero means a phone is the car's
telephone (its own call path, iDrive's call screen). All zero, or no such instance (error), means the call is only over
CarPlay. No answer within 1.5 s means not known, and nothing is done. Another phone as the car's telephone while the
iPhone is only on CarPlay counts as "a phone" too; then nothing is done for the iPhone's call.

### A call only over CarPlay: the source

When no phone is connected to the car's telephone, the iPhone's calls come only over CarPlay (the iPhone reports a call
from ringing or dialling to the end). Then the source goes to CarPlay's (f6) unless it is already, so the call plays in
CarPlay's sound. When the call is over, the source goes back to the one before (or f6 is removed when there was none),
unless the driver chose another source meanwhile. Car sources left for the call (Bluetooth audio, USB, ...) are
presumably paused by iDrive itself on the switch, as on any source change (not checked). The phone is not paused for our
switch back.

In the CarPlay-only call mode our own 093 and 090 are not the car's call (no `nbt-aa-call`), and without a rule the
iPhone's call counted as "only over CarPlay" and the source went to CarPlay's media source over our call connection (the
telephone volume showed briefly, then the entertainment volume). So in that mode the switch waits: none while a ring or
call path is asked for or held, or within 2 s of it, none in the first 4 s of a call (the paths come up within about
2 s). Only a call without the paths (failed: its sound is in CarPlay's media mix, which needs CarPlay's source to be
heard) switches.

### Restore audio source

The main source when a session starts (from 100E's table: radio, Bluetooth, AUX, ... or none) is kept. When that session
ends while Android Auto's or CarPlay's source still plays, `nbt_knob` switches back to it (053, as to f6), or removes
Android Auto's source (054) when there was none. A session that drops for less than 5 s and comes back (USB reconnect) is
the same session. It does nothing when the session started on Android Auto's source already, or when the driver chose
another source meanwhile. On by default; unticked in the plugin's checkbox it is the file `restore-source-off` in the
package.

"Resume playback when coming back" (Settings, ticked unless `resume-back-off`): when leaving CarPlay or Android Auto
(`nbt-aa-hidden` created) it remembers whether the phone was playing on our audio source. When coming back
(`nbt-aa-hidden` removed), if it was playing when we left and is no longer (for example because the driver listened to FM
radio or HDD in iDrive), the car's source goes back to ours and playback resumes. Not while a call is up, and a manual
pause is never resumed if the source never left ours.

"Listen to audio" (HMI plugin; `/fs/ram3/nbt-aa-listen`): the source goes to Android Auto's or CarPlay's and the phone's
music plays. It is never a pause: CarPlay gets PLAY 126 (the media HID's play; nothing when it already plays, its
playback state can be unknown), Android Auto gets PLAY_PAUSE 85 only when not playing (126 drops its session). The
plugin ticks the item from the source files.

### Trip computer from the cluster

A box over Android Auto, drawn by `nbt_decoder`. iDrive's own trip computer page gets its data from the cluster over
MOST: HmiMain3D's CPxyKombiInterface, FBlock E0/00 at 0101. Status payloads (big endian; the first u16 is 0 in every E0
status):

| Function | Name | Payload |
| --- | --- | --- |
| 509 | BordcomputerAverage | `00 00 01bd 01a5 0043 004a 01 01`: u16, speed 1, speed 2, consumption 1, consumption 2 (x0.1; 2 is the trip computer's), speed unit, consumption unit |
| 510 | BordcomputerTravelStart | `00 00 07ea 17 0c 04 0b`: u16, year, day, hour, minute, month |
| 511 | BordcomputerTravelData | `00 00 0000 2c 001e 0000`: u16, hours (assumed), minutes, km, s16 (meaning not traced) |

The cluster also sends them to iDrive's notification registrations; our route sees those copies too. A Get from our own
device every 30 s keeps them fresh (the cluster answers us and iDrive's registrations alike). The latest values go to
`/fs/ram3/nbt-aa-tripkombi` (key=value lines) whenever one changes. `NBT_TRIP=0` switches it off. The cluster is polled
only while CarPlay or Android Auto is on screen, the overlay is on and the HMI plugin is up; unconditional Get polling
while idle or locked can keep KOMBI and the MOST ring awake.

### Volume popup

The audio master 100F sends the HMI FBlock 20/00 fkt C08 Status, 5 bytes, once per step, also on mute (level 0) and
unmute: `01 00 LL 00 64`. Byte 0 is 01 (the entertainment volume, assumed), bytes 1 and 2 the level, byte 3 the kind
(00 entertainment, 19 the telephone, seen only in calls), byte 4 the maximum, 100. Read as 16 bits, bytes 3 and 4 would be
0x1964, which made the popup show "Entertainment" almost empty during a call. Eight steps up are 0x25 to 0x32. C30 to 2011
carries the raw step, 0x16 to 0x1d.

The keys: knob 15/0C C01 (`02 01` right, `01 01` left, `00 00` released), mute 15/0C C04 (01 pressed, 00 released),
steering wheel 15/02 401 (`00 00 02 01` up, `00 00 01 01` down, `00 00 00 00` released). During a call the keys set the
telephone volume.

Each C08 becomes one line in `/fs/ram3/nbt-aa-volume` for `nbt_decoder`'s volume popup: `<n> <level> <max> <muted> <type>`
(n counts up; type 1 entertainment, 2 telephone, 0x100 plus the kind byte for others). Muted means the level is 0 within
1 s after the mute key, until a level above 0 (level 0 from turning down is not muted). Not written in a `--trace` copy.

The popup shows only in response to the driver's volume controls (knob, mute, wheel + / -). The audio master also sends
unsolicited C08 on source switches and prompt or call transitions. Real volume steps arrive within about 150 ms. 100F
sends a revert C08 (`01 00`, entertainment) about 500 ms after telephone volume adjustments, so the window after a key is
350 ms and entertainment (kind 0) C08 is suppressed while a telephone call is active or right after a telephone volume
step.

### Hold state: BACK, MENU and the hard keys for iDrive

The hold state is a TerminalUI page in full screen (`aa_entry_plugin`). iDrive gives it the controller (HmiMain3D
`CTerminalUIState::changeToFullscreeenView` registers its view events, `changeToNormalView` unregisters them). Of the
hard keys, MENU and BACK no longer reach iDrive; OPTION, COM, MEDIA, NAV and MAP still do.

- BACK: a short press goes to the phone (sent on the release, press and release). A long one (`NBT_BACK_LONG_MS`,
  default 700 ms) goes to iDrive instead: the picture hides (`nbt-aa-leave`, `nbt-aa-hidden`) and BACK is remembered.
- MENU: only the picture hides and the page is left. Sending it to iDrive the same way as BACK does not work.
- For a remembered key `nbt_knob` writes `/fs/ram3/nbt-aa-tuikey`. The plugin puts the page back to normal view and
  answers with `/fs/ram3/nbt-aa-rekey`, on which the same key is sent to iDrive (within 3 s), which acts on it as usual.
- iDrive acts on MENU on the press, and a second press while its MENU is still down seems to count for nothing (BACK,
  which iDrive acts on at the release, behaves the same). So the MENU for iDrive goes only after the driver's MENU is
  released, or 3 s after the press if no release comes.

"Hold BACK to show" (unticked: `hold-back-off` in the package, looked at on every press): BACK held `NBT_BACK_LONG_MS`
while the picture is not on screen brings Android Auto or CarPlay to the front (show request). iDrive acts on BACK only
on the release, so the long press is seen first; by then the full screen hold page has the controller.

A hard key that stays with iDrive (MENU, OPTION, COM, MEDIA, NAV, MAP: keycode 0) while Android Auto is on screen is
reported to the HMI page (`aa_entry_plugin`) so it does not pull the page back, and the picture is hidden at once: the
plugin reacts only to a focus change of its hold state, which does not come when the state had already lost the focus.
The same key while the picture is hidden also reports it: a show request may still be pending in the HMI plugin (its
retry after an ignored focus event) and must not pull Android Auto back over the screen the driver chose.

Our own hard key (`sendHmiKey`: MENU for iDrive's call screens, the driver's MENU sent again) comes back through the
controller's messages. It is not the driver's, so it causes no leave (the plugin would take it for "the driver chose
iDrive" and drop its show). Only that key (`ownKey`) counts as ours.

On this controller the key after NAV is TEL (bit 40, "MAP" in `ccs_decoder`'s names) and the one called COM is RADIO.
With "Forward to CarPlay / Android Auto", MEDIA, TEL (only when no telephone is connected in iDrive) and NAV open the
phone's own app instead of iDrive's. A BACK for the HMI plugin (after a call) is iDrive's, never the phone's.

The HMI plugin can ask for a hard key (`sendHmiKey`). The controller sends to the HMI at 2021 (C20 from 3002 to 2021, and
its periodic E5/0F C06 too). Before any controller key has been seen the addresses of the periodic C06 (every 2 s) are
used, as for the favourite buttons; sending to the wrong address (2025) means iDrive never gets the key. The first
controller message after an HMI start is dropped by iDrive (it only marks the controller "alive"), and so is any with
counter ff: one ff message goes first while the controller is silent.

The car's icon (CarPlay's BMW icon through requestUI, Android Auto's "exit to car" in `aa_video_capture`) writes
`/fs/ram3/nbt-aa-oem`. By default it acts as MENU, the way the driver's MENU on our page goes (the plugin lets it through
the full screen page, then it goes to iDrive: iDrive's menu). With "BMW to favourite 8" (Advanced, `bmw-to-fav8`) it
presses favourite button 8, whatever the driver has put there.

The voice button held (CcsInput sends SEARCH 84, "PTT") starts Siri or the Google Assistant, unless "Hold voice button
for Siri / Google Assistant" is unticked (Advanced, `voice-off`); then the long press stays with iDrive's voice control,
which sees the button anyway. With no session the main page is in full screen too, which keeps BACK from iDrive, so a
short BACK is sent to iDrive again as a long one.

Decoder mode: with `decoder.mode` the show waits until the head unit has run for `decoder.showdelay` seconds (default
40). When the picture was brought to the front while iDrive was still starting, `nbt_decoder`'s window got stuck for good
(a picture up at 22.8, 31.5, 32.0 and 33.3 s after boot got stuck; at 34.3 s it worked; opened by hand later it always
worked). The session itself starts as early as it can.

### --trace and --notify

`--trace` is an observe-only log of every MOST message this client receives (header and the first 48 payload bytes; 600
for `--notify CA`), to learn what the HMI sends to VideoApp's VideoConnectionMaster and VideoSink when a stock video page
opens. Nothing is sent, except by `--notify`. `--filter D7,D8` keeps only these FBlocks (plus everything to and from our
device). `--notify CA`: a trace copy subscribes to all properties of these FBlocks (instance 00) at 2020 to 202F, the head
unit's devices (which one hosts an FBlock changes between boots), and unsubscribes at its end. The host then sends what it
sends its other subscribers, for example iDrive's HMI the cluster's list (FBlock CA, KombiMiscFkts: KIListInfo,
KIListContent, KIListPosition in HmiMain3D), which is otherwise only sent away from the head unit, out of a tap's
sight. A device without the FBlock answers with an error, nothing else.

### Cluster lists: behaviour

`nbt_knob` sends the cluster (device 0101, FBlock CA) lists of its own in the HMI's format (`core/knob/kombi_list.hpp`). It all
runs on the main thread (`kl::step`, every loop round); the MOST callbacks only queue the steering wheel's events
(`kl::event`) and note the HMI's lists (`onKombi`).

- Phone (CarPlay-only call mode, "Maintain Bluetooth" unticked, with CarPlay; `nbt_carplay`'s RAM files, `plugins/carplay/link/iap2/iap2.c`):
  - PHONE without a call: the iPhone's recent calls (names where known), or its favourites first with "Favourites before
    Recent calls" (Advanced, `favourites-first` in the package). The roller moves, its push or PHONE again dials the one in
    focus (`nbt_carplay`: InitiateCall); a long push switches between the two lists. It is shown on the key's release,
    again 250 ms later and, until the HMI's notifications come, 3.4 s later.
  - Incoming: number or name, Accept (the hook key), Reject (`nbt_carplay`: EndCall), for as long as it rings.
  - Dialling: number or name, "Dialling number...", Hang up, while it dials.
  - In a call: name, number, Hang up, for 5 s after it starts and after each push (the push in the list: Hang up, the
    hook key). Ended: "Call ended", 3 s. These are the HMI's own call screens; the phone's signal bars come from the
    iPhone's signal strength.
- Track (CarPlay, the source ours): a push shows the title between next (top; the cluster draws symbol 01 so) and previous
  (bottom), the focus on the title. Turns move the focus, a push acts on it: next, play-pause, previous. It closes 10 s
  after the last action (a track change can take a while). With no list open a turn skips at once (up next, down
  previous). It matches the HMI's Bluetooth audio skip list. Android Auto: turn and push are the media keys (no title
  from Android Auto here).
- Overlay menu (a long push, any session, the source ours): "Start avg speed" (or the running average; a push stops it),
  Trip, Vehicle, Hidden, Large (the overlay's mode, marked as the radio marks its station; a push switches and keeps it
  for the next session), "Alt. position" (`decoder.altoverlay`, as the Advanced setting).
- A list closes 5 s after the last action (the track list 10 s, call screens as above).

The HMI keeps sending its own lists for the same keys (PHONE: "Connect telephone", the roller: its media list) and closes
them 3 to 4 s later; the cluster shows the last one it got. So `nbt_knob` subscribes to the HMI's FBlock CA (notification
SetAll at 2020 to 202F, as `nbt_knob --notify`; every 10 s until the HMI answers) and sends its list again 40 ms after
each list or close of the HMI's while one of ours is up. The HMI's position updates (C03) are left alone.
