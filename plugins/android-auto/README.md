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
