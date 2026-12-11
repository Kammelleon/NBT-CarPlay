# Android Auto plugin: notes that do not fit in code comments

## Audio output (aa_media_out)

ConnectionMaster connection f6 is a main audio source that the amplifier builds without a medium. iDrive keeps it
selected, shows no player for it and does nothing on the steering wheel rocker. It plays the io-amp input
`input_stereo_1`. Android Auto music (channel 9) is therefore written there, and nbt_knob makes f6 the Android Auto
audio source: it switches to it on play or NAV in Android Auto and pauses the phone when the source is left.

The phone's streams are mixed into one 48 kHz 16-bit stereo stream (the format the A2I beep uses):

| channel | stream   | format                                       |
|---------|----------|----------------------------------------------|
| 9       | media    | 48 kHz stereo                                |
| 8       | guidance | 48 kHz mono (`NBT_GUIDANCE_RATE`), prompts   |
| 16      | system   | 16 kHz mono, if the phone uses it            |

Mono is doubled and other rates are interpolated to 48 kHz. Media is turned down while a prompt or system sound plays.
Each stream waits for a small reserve before it plays (and again after running dry). Media is cut back when the phone
has queued more than about 0.5 s, so the delay stays short.

Prompts while another source plays (`NBT_AA_PROMPT_OUT`, `input_stereo_3`): guidance and system sounds go there instead
of the main mix whenever the main source of the car is not Android Auto's (`NBT_AUX_SOURCE`). nbt_knob writes the main
source to `/fs/ram3/nbt-aa-source`. It builds connection b8 for the prompts on request (`/fs/ram3/nbt-aa-prompt`, answer
`nbt-aa-prompt-ready`), which mutes the main source while the prompt plays, and removes it 0.8 s after the prompt.

Flow control: the session acknowledges the audio frames of the phone only once they are played (deferred acks). The
module reports what left its queues through the consumed callback, so the phone sends at the speed the car plays.

The A2I client library is loaded with dlopen (`/opt/sys/lib/liba2i_client.so`, as in nbt_a2i_beep), so nothing extra is
needed to build. A writer thread fills the A2I buffers as the input asks for them, with silence while nothing plays.

### Main output: f3 and input_multich_0

The music plays as main source f3 (iDrive's Online Entertainment 1) instead of f6. In cars with rear-seat screens f6
belongs to the rear and the car refuses it, so there would be no music (GitHub issue #73). f3 plays the io-amp input
`input_multich_0`, which takes 8 channels, 16-bit, 44.1 kHz: left on channel 0, right on channel 1, zeros on channels
2 to 7, in 4096-byte buffers (256 frames, 5.8 ms). 11 buffers are in flight, which is about 64 ms of reserve; 3 if the
input refuses 11. The mix stays 48 kHz stereo and one linear 48 to 44.1 kHz step happens at this output. The car
accepts f3 without OE coding.

Only the first program that opens `input_multich_0` is heard, because the input is shared with Music Collection (HDD),
CD and USB. The output is therefore opened at the session start and kept open, and nbt_knob asks for f3 only once
`/fs/ram3/nbt-aa-out-open` exists. It stays open only while f3 is active or nbt_knob is switching to f3
(`/fs/ram3/nbt-aa-out-want`), so HDD playback is never muted.

### A2I outputs: package size and priority

Packages of 1024 bytes (5.3 ms) mean about 190 packages a second. If the writer also polls GetNotification every
millisecond, that is about 1000 wakeups a second per output, which competes with the session and the decoder for the
CPU and makes the knob input on the Android Auto picture slow. Packages are therefore 4096 bytes (21 ms), and the writer
sleeps until shortly before the next package is due. `NBT_A2I_BUF` and `NBT_A2I_PACKAGES` override the size. If the
input refuses the size, 1024 bytes in 2 packages is used.

With 2 packages io-amp has only one package (21 ms) of slack. A writer thread that runs late then leaves a gap, heard
as choppy sound while the CPU peaks, even when the queue never runs dry and the acks pace the phone. The default is
therefore 3 packages (one more in reserve, 64 ms in all), and the writer threads run above the normal application
priorities (`NBT_A2I_PRIO`, default 21, SCHED_RR; 0 leaves the priority unchanged).

### Prompts while another source plays

The main output plays only while the main source of the car is Android Auto's (f3). On any other source (radio,
Bluetooth, AUX, none) guidance and system sounds go to the second output (`NBT_AA_PROMPT_OUT`, `input_stereo_3`), which
the amplifier plays while connection b8 (browser, interrupting: the main source is muted meanwhile) is built. nbt_knob
owns the MOST link. It writes the current main source to the source file, builds b8 while the prompt request file exists
and writes the prompt-ready file once the amplifier has built it. Until then the prompt waits, for up to 2.5 s.
When the prompt is over, b8 is removed after 0.8 s.

When Android Auto is the source, prompts are mixed over the music and the music is ducked to 25% (about -12 dB, a 50 ms
ramp down and a 0.5 s ramp up), as in CarPlay. With the "Always mute audio when announcing navigation" setting
(`prompts-mute` in the package data folder) prompts always go over b8 and mute the music instead.

nbt_knob may have built b8 for the Assistant already and writes the prompt-ready file only once, so the module never
removes that file; nbt_knob removes it whenever b8 goes.

### Google Assistant

The reply of the Assistant comes on the media stream. When another source plays, the main output is not played by the
car, so the reply would be lost. From the VoiceSessionRequest START of the phone (session patch voice-session) the
media stream goes to the prompt output with the guidance. After STOP it stays there until no media sound has arrived
for a quiet period, so a reply that starts or ends after STOP is heard in full.

### Audio gain

The setting "Audio gain" (Advanced) holds a level from -24 to +24 dB in 3 dB steps (none is 0 dB) in the file
`audio-gain` in the package data folder. While the gauge is turned, the level is also written to
`/fs/ram3/nbt-aa-gain` and polled every 50 ms outside the audio thread, so the change is heard at once. The gain scales
the mixed output: media and prompts, but not calls, which go through the call path of the car.

At 0 dB and below the output is plain linear scaling with a 20 ms smoothing that avoids clicks. Above 0 dB a
stereo-linked two-band loudness maximizer works:

- a 2nd-order Linkwitz-Riley crossover at 250 Hz splits bass from mids and highs (low pass plus inverted high pass sum
  to a flat all-pass);
- each band is compressed 2:1, stereo-linked, with an instant attack and a 40 ms release;
- each band goes through a tanh saturation (20000 for the bass, 24000 for the highs);
- the output ceiling is -0.34 dBFS (31500).

Every +3 dB step from 0 to +24 dB then raises the perceived loudness cleanly, without intermodulation of bass on
vocals. The table of linear factors is 10^(dB/20) times 4096.

[`launch/`](launch/README.md) contains the supervisor's Android Auto launch code (PolyForm-Noncommercial-1.0.0).

## Video capture and live session (aa_video_capture.cpp)

The file runs one Android Auto session (the NBT-AAD core, `nbt::AASession`) over the USB accessory link of the phone and
handles what the head unit needs from it. It is part of the oneplus_native program (`--capture-video`).

Two modes:

| mode                    | behaviour                                                                                      |
|-------------------------|------------------------------------------------------------------------------------------------|
| capture (diagnostics)   | H.264 frames go to `<prefix>.h264` with an index `<prefix>.csv`, bounded by time, frame count and 8 MB |
| live (the product)      | `NBT_AA_LIVE_FIFO` is set by native_service. H.264 goes into annexb.fifo for the decoder through a queue and a writer thread, iDrive controller keys come in from input.fifo, navigation guidance goes out to nav.state for nbt_cluster. It runs until SIGTERM |

Data flow:

- USB transfer callback, reader thread, socket pair, AASession (TLS, protocol)
- AASession video callback, `save()`, live queue, `live_writer` thread, annexb.fifo, fifo_http, decoder
- input.fifo (nbt_knob), `handle_input()`, AASession key and rotary events
- AASession navigation callback, `nav_status()`, `/fs/ram3/nbt-aa-native/nav.state`

### Session stage

`nbt_session_step` writes one line to `/fs/ram3/nbt-aa-step` and replaces it at each stage. It is `ready` once the first
picture has arrived, and the plugin then shows "Device connected". The NBT-AAD core calls it at the version exchange, the
TLS handshake, the service discovery and the channel opening
(`plugins/android-auto/patches/nbt-aad-session-steps.patch`). This file calls it at the video configuration and at the
first frame.

### Navigation status (channel 10) and nav.state

Message ids and protobuf field numbers (aasdk navigationstatus):

| id     | message                  | fields                                                                                      |
|--------|--------------------------|---------------------------------------------------------------------------------------------|
| 0x8003 | NavigationStatus         | 1 status (1 active, 2 inactive, 3 rerouting)                                                |
| 0x8006 | NavigationState          | 1 steps[] {1 maneuver {1 type, 2 exit_number, 3 exit_angle}, 2 road {1 name}, 3 lanes[] {1 directions[] {1 shape, 2 highlighted}}} |
| 0x8007 | NavigationCurrentPosition| 1 step_distance {1 distance {1 meters, 2 display_value, 3 display_units}}                   |
| 0x8004 | NextTurnEvent (older phones) | 1 road, 2 turn_side (1 left, 2 right), 3 event, 6 exit_angle                            |
| 0x8005 | NextTurnDistanceEvent (older phones) | 1 distance_m, 3 display_distance_e3 (1/1000 of the unit), 4 unit              |

The maneuver type is an `androidx.car.app.navigation.model.Maneuver` `TYPE_*` value. The display unit is 1 m, 2 or 3 km,
4 or 5 mi, 6 ft, 7 yd. nav.state is written atomically (temporary file and rename) whenever something changes; the file
is small and in RAM. The first step is the next maneuver and the second step is the maneuver after it.

Lanes of a step are the repeated field 3, each lane holding repeated LaneDirection `{1 shape, 2 highlighted}`. They are
written as a text such as `4h,1o,1o`, from left to right. Per lane the highlighted direction is used, else the first.
Shapes: 1 straight, 2 and 3 slight, 4 and 5 normal, 6 and 7 sharp, 8 and 9 u-turn left and right. `h` is highlighted,
`o` is other.

### Video queue

Writing H.264 into the decoder FIFO directly from the session thread blocked that thread whenever the decoder fell
behind, for up to 2 s per frame. Media acks and controller keys then queued behind it, which gave 3 to 4 s of input lag,
the phone throttled the video and finally ended the session. The session thread therefore only queues the access unit and
a writer thread feeds the FIFO. When the queue exceeds its budget, frames are dropped up to the next IDR picture, so the
decoder always resumes on a clean picture and the session thread never waits.

Video flow control (`AASession::setDeferredVideoAcks`): each video frame is reported once it was written into the decoder
FIFO or dropped, and only then acked to the phone. The phone can be at most its video window (10 frames) ahead of the
decoder. `NBT_AA_VIDEO_ACKS=0` acks on arrival instead.

`NBT_AA_PAD` (bytes): a static Android Auto screen is only about 600 bytes per frame (about 16 KB/s), so any byte-sized
input buffer of the decoder chain (HTTP client, demuxer) delays the picture by seconds. Each access unit is padded with
one H.264 filler NAL (type 12, ignored by decoders) up to this size.

The decoder only knows that a NAL unit, and so a picture, is complete when the next start code arrives, which is the next
frame of the phone. Waze and the Android Auto screens send 30 to 60 frames per second, YouTube Music only a few, so the
focus change of the knob showed up late there. An access unit delimiter (type 9) after each frame starts the next access
unit at once, and nbt_decoder decodes the picture as soon as it sees it.

### Screen focus and background

When the phone asks for the screen back (the "exit to car" icon in the Android Auto rail, picked with the controller), it
stops the video, the decoder runs dry ("stream inactive"), the service ends the session and the phone refuses the
reconnect, which is the "connected but nothing works" drop-out. This head unit has no native screen to hand back to
(MENU leaves Android Auto), so the projection is given back to the phone half a second later. The request also triggers
the car's action for the car icon, as in CarPlay (nbt_knob, MENU or favourite 8).

`NBT_AA_BG_FOCUS=1` (native_service sets it in decoder mode unless `decoder.bgvideo`): while the Android Auto page is not
on screen (`/fs/ram3/nbt-aa-hidden`) the phone is told it lost the screen (video focus NATIVE). It pauses the video and
sends a fresh key frame when the page comes back. When the variable is unset, the phone keeps streaming in the
background.

### Clean end

An abrupt end (service restart, decoder gone) leaves Android Auto on the phone stuck until it is force-stopped: the next
VersionRequest is answered with "Invalid channel ... premature encryption". Before stopping, a ByeByeRequest is sent and
the session keeps pumping both directions for up to 1 s until the ByeByeResponse of the phone ends it.

### Controller keys

nbt_knob writes lines `R <key> <delta>` (rotary) and `K <key> <0|1>` (key up, key down) into the input FIFO. It is opened
O_RDWR so that it never reports EOF when nbt_knob is not running. Only the keys declared on input channel 7 are accepted,
all of them in the keycodes_supported of the DHU template, which lists 65536 to 65543:

| key                          | code                      |
|------------------------------|---------------------------|
| HOME, BACK, CALL             | 3, 4, 5                   |
| DPAD                         | 19 to 23                  |
| SEARCH                       | 84                        |
| ROTARY, MEDIA, NAVIGATION    | 65536, 65537, 65538       |
| TEL (opens the phone dialer) | 65540                     |
| PLAY_PAUSE, NEXT, PREVIOUS (steering wheel) | 85, 87, 88 |

### Day and night

Android Auto's night mode (dark maps at night) follows the setting "Color scheme" (Advanced): the file `color-scheme` in
the package holds `day` or `night` and forces it. "Automatic" (no file) follows the headlights. This NBT has no day/night
car data property, so the HMI plugin writes the CDS value `controls.headlights` to the headlights file as
`{"headlights":N}`, where 0 is day and anything else is night. The result is 1 for night, 0 for day and -1 for unknown
(Automatic without a headlights value, or an error answer), in which case the phone keeps what it has. The value is
checked once a second, so a change applies at once. It is read before the session starts, because the phone asks for the
NIGHT_MODE sensor early.

### Entry point

`nbt_video_capture_run(transfer, context, prefix)`: `transfer` is the USB bulk transfer callback (direction 0 is to the
phone, 1 is from the phone) and `context` its transport. `prefix` is the capture mode file prefix; it must be under
`/fs/ram3/nbt-aa-` when running as root. The result is 0 when the session produced video, 2 for bad arguments or files and
3 when the session failed.

## Microphone (aa_mic)

The phone opens the microphone over the Android Auto connection (channel 14, offered by the NBT-AAD service
discovery). The session answers the request and sends what `postMicData` gets. While the microphone is open, a thread
captures from the audio manager of the car through the A2I client (liba2i_client, loaded with dlopen as in
aa_media_out):

- endpoint `/output_multich_0`, 22050 Hz, 4 channels, 16-bit. This is the microphone bus of the plain NBT. The NBT Evo
  has an echo-cancelled `/output_mono_AirPlayUL` instead, which this NBT does not offer.
- the phone gets 16 kHz mono 16-bit: channels 0 and 1 averaged, interpolated to 16 kHz, amplified, in 16 ms chunks.
- there is no echo cancellation: the phone turns its own sound down while the Assistant listens.

Environment, set by native_service or by hand:

| variable                                         | meaning                                                       |
|--------------------------------------------------|---------------------------------------------------------------|
| `NBT_MIC=0`                                      | microphone off; the request is still answered, without sound  |
| `NBT_MIC_GAIN=n`                                 | amplification 1..16, default 4                                |
| `NBT_MIC_ENDPOINT`, `NBT_MIC_RATE`, `NBT_MIC_CHANNELS` | another A2I endpoint and its format                     |

## oneplus_native (oneplus_aoa.c)

The program works with any Android phone. It is bounded: it handles one given bus and device and never scans all
devices. native_service calls it as `--switch-aa <bus> <device>` and `--capture-video <bus> <device>`; the second is the
live session and is built with `-DNBT_AA_CAPTURE` (see aa_video_capture.cpp).

| option          | what it does                                                                                      |
|-----------------|---------------------------------------------------------------------------------------------------|
| `--query`       | sends GET_PROTOCOL only                                                                           |
| `--switch-aa`   | also sends the identity strings and START, once                                                   |
| `--version`     | sends one Android Auto version request and reads the response, without TLS                        |
| `--tls-inspect` | adds one fresh ClientHello and records the public server flight, then closes                      |
| `--reset`       | `usbd_reset_device()` on the given device: the software version of pulling the cable              |

`--tls-inspect` never completes TLS and never sends AUTH_COMPLETE or application data. None of the options sends
SET_AUDIO_MODE, changes the configuration, stops a driver or retries. `--reset` is the one exception to the
"no reset" rule; native_service uses it after a failed attempt. The phone identity for it is `NBT_PHONE_ID`, or the
accessory ids when `NBT_RESET_AOA=1`. `usbd_reset_device` is looked up at run time, so an io-usb without it only makes
the reset fail.

Other phones: `NBT_PHONE_ID=vvvv:pppp` is the normal USB identity of the phone (native_service sets it from
phones.txt). `NBT_AOA_PRODUCT=2d01` is for a phone that enumerates as accessory plus ADB (USB debugging on).

Bulk transfers: the completion is awaited 1 s longer than the usbd_io timeout, and 2000 ms is used everywhere except
for the bulk IN reads of the session. A read that gave up after 2 s without data ended the reader and so the session,
while the session itself allows silence for as long as native_service sets (15 s). An IN read therefore waits 20 s, and
a failure is logged with its USB status, so a real USB drop can be told from a pause.

## Inventory programs (connection_inventory.c, usb_inventory.c)

connection_inventory lists the connections to a process using only the kernel call ConnectServerInfo (QNX 6.5), so it
opens no device, sends no message and reads no fd names. This avoids `pidin fds` and `io_fdinfo`, which call into
services that may not respond. A connection shows that a client exists; it does not prove exclusive ownership.

usb_inventory observes USB insertion and removal notifications with `usbd_connect` and `usbd_disconnect` (QNX 6.5). It
does not attach, open endpoints, run control transfers, switch modes or signal drivers.
