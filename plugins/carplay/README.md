# CarPlay plugin notes

Protocol and device knowledge that used to sit in source comments, by source file. The sections follow the order of the code.


## carplay.h


### `say`

say(): one log line. A call site (its format string) that goes on printing is limited: SAY_BURST lines at once, then one a second; what is left out is counted, and the site's next printed line ends with " (+N more)". say_always(): without that limit ("summary:", "stuck:").


### `enum`

The session's stage for the CarPlay / Android Auto page: one line in /fs/ram3/nbt-aa-step (native_service removes it when the session is over), "ready" once the first picture arrived (the page shows "Device connected"). Only forward: a step of a lower rank than the last one is not written (iAP2 runs again in the AirPlay tunnel). The wired texts are worded for the driver and only name stages that last long enough to be read; the wireless texts are as they were.


### `enum`

util/util.c: how far the session came and why it ended, for the log's last line summary: result=<CODE> phase=<PHASE> ran_ms=<n> usb_ms=<n> link_ms=<n> pair_ms=<n> iap2_ms=<n> setup_ms=<n> first_frame_ms=<n> frames=<n> (one line, ASCII, under 300 characters; a field whose step was not reached is left out). native_service reads what follows "summary: " from the end of this log. Nothing else is written.


### `usb_ms`

PH_USB_STACK -> PH_USB_PIPES: the wait for the iPhone, attach, CarPlay request, configuration, pipes


### `link_ms`

PH_USB_PIPES -> PH_CARKIT: lwIP, multiplexor, lockdown, pairing if any, carkit


### `iap2_ms`

PH_CARKIT -> PH_CARPLAY_START


### `setup_ms`

PH_CARPLAY_START -> PH_AIRPLAY_SETUP: the iPhone's connection, AirPlay pairing, auth-setup, SETUP


### `first_frame_ms`

start of the program -> PH_VIDEO


### `cp_stuck`

from the session's loop in the main thread: "stuck: phase=<PHASE> for <n> s" when the phase is 30 s old and no frame came, then once a minute. Only a log line: nothing is ended

[`launch/`](launch/README.md) contains the supervisor's CarPlay launch code (PolyForm-Noncommercial-1.0.0).
[`knob/`](knob/README.md) contains the knob's CarPlay-only call mode (PolyForm-Noncommercial-1.0.0).

## calls/a2i/a2i.h


### Overview

nbt_carplay: the NBT's audio manager client library (/opt/sys/lib/liba2i_client.so), loaded at run time.

What is known of it: A2I_Client_Open(&handle, &config) with a 76-byte configuration, then for output: GetBuffer, fill, Out_Write (the stream starts on the second write with the "legacy" cookie), GetNotification = 0 when the next buffer is wanted; for input (microphone): Start, then GetNotification = 0 when a buffer is filled, GetBuffer; Stop, Close.


## link/acp/acp.c


### Overview

registers are read by writing the register number and reading after a pause (an immediate read fails with EIO while the chip wakes up); version 03 = 2.0B, protocol 2.0, RSA-1024 / SHA-1, certificate 908 bytes; a signature takes about 1.5 s. Used by iAP2 (authentication) and AirPlay (auth-setup), one at a time.


### Near `for (i = 0; i < g_certn; ++i)`

diagnostic: the car's own iPod handler can read the same chip at the same time. A checksum (FNV-1a) of what was read tells a damaged read from a certificate the iPhone refuses for another reason: it must be the same in every session; a slow read is a hint of the same clash


## airplay/airplay.c


### Overview

nbt_carplay: the AirPlay receiver CarPlay talks to (step b), as xcertplay (GPL-3.0, github.com/shilapi/xcertplay).

```
After CarPlayStartSession (iAP2 4301: our address, port 7000 and Ed25519 key) the iPhone connects over the NCM link:
  GET /info              what we are: screen 1280x480, knob, audio formats, HID devices (binary plist)
  POST /pair-setup       SRP-6a (PIN 3939), Ed25519 identities exchanged (TLV8); the iPhone's key is kept
  POST /pair-verify      X25519 + Ed25519: the shared secret; from then on the control connection is encrypted
                         (ChaCha20-Poly1305 frames {u16 LE length, ciphertext, tag}, counters as nonces)
  POST /auth-setup       the car's authentication chip signs SHA-1(our X25519 key | the iPhone's), AES-CTR
  SETUP (no streams)     timing (NTP-like, UDP) and event ports; enabled features
  SETUP streams          screen 110 (TCP), audio 100 / 101 (UDP); per stream keys from the shared secret
  RECORD, TEARDOWN, POST /command (modes, UI requests), POST /feedback (audio clocks)
The event connection (we listen, the iPhone connects) carries our commands: HID reports (knob, media keys), Siri,
key frame requests.
Wireless (docs/WIRELESS-BRIDGE.md): deviceID and bluetoothIDs are the bridge board's Wi-Fi and Bluetooth addresses,
and the iPhone moves iAP2 into stream 130 (clientTypeUUID E9459FD0-..., as xcertplay's IapTunnel): it connects to
the data port we give and sends ChaCha20-Poly1305 frames (key from "DataStream-Salt<seed>" /
"DataStream-Output-Encryption-Key") of packages {u32 BE size, ..., u32 BE type at 16, body at 32}; the bodies of type
"comm" are iAP2 bytes. Ours go back as the command iAPSendMessage {data} on the event connection. link/iap2/iap2.c runs
the link (identification, authentication again) as long as the stream lasts.
```


### `MIC_PAYLOAD_TYPE`

The RTP payload type of our microphone packets: 100, as sent since the first CarPlay calls. Nothing in the SETUP names one; audio/mic.c now uses the value it is given instead of its own constant. The iPhone's own packets on stream 100 log theirs (audio/audio.c "first packet"), to compare.


### `g_cur`

The current session: the last one that finished pair-verify. The screen, the audio streams and the microphone belong to the whole process: only the current session sets them up (SETUP of streams), tears them down (TEARDOWN) or ends them with its own end; a SETUP of streams from an older session is refused (403), its TEARDOWN ignored, as in the GPL fork of this code ("Modified by OrpheeGT"). Before, an older session's SETUP or end closed the current one's screen and sound.


### `F_ASSISTANT`

LPCM format bits (xcertplay CarPlayAudioFormats, wired): bit 2+2i mono / 3+2i stereo for 8, 16, 24, 32, 44.1 kHz, 14 / 15 for 48 kHz. Assistant mono 24-48 kHz, navigation / alerts mono or stereo 44.1 / 48 kHz, telephony mono 8-24 kHz, media stereo 44.1 / 48 kHz, microphone mono 8 / 16 kHz. Wireless (xcertplay's wireless table, Opus on): media also as AAC-LC 44.1 / 48 kHz stereo on stream 102 (bits 22, 23), the iPhone picks it over Wi-Fi; the rest Opus mono (bits 28 / 29 / 30 = 16 / 24 / 48 kHz): assistant 24 / 48, navigation / alerts 48, telephony 16 / 24 / 48, microphone 16 kHz. Decoded / encoded in audio/codec.c.


### `OEM_DIR`

"Prefer rounded corners": unticked (the default) square corners, ticked CarPlay's own rounded ones. The keys are those ChairPlay sends, written here again: square = cornerMasks true in the main display's description (the screen masks its corners itself, so the iPhone draws none) and no safe area in the view area when none is set; rounded = neither, a full-screen safe area drawn over, which is what this code sent before (the iPhone's rounded default). A guessed cornerRadius key, sent for "rounded" until now, did nothing and is gone.


### `OEM_DIR`

The car's own icon in CarPlay: oemIconVisible, oemIconLabel and oemIcons (PNG data, its size, prerendered) in /info, the keys ChairPlay (GPL-3.0) sends, written here again. Pressing it, the iPhone sends requestUI (enhancedRequestCarUI is declared): nbt_knob does the car's action (/fs/ram3/nbt-aa-oem; MENU, or favourite 8 with "BMW to favourite 8"). The label: the package file carplay.oem-label, else "BMW". The picture, the first there is: carplay.oem-icon.png in the package (a PNG of at most 192 x 192 and 200 KB); the car's own logo (oem_icon_car: the NBT's iPod logo, read from the head unit at each start; no picture is shipped); a plain round one drawn here.


### `oem_icon_car`

The car's own logo: the NBT keeps the logo it shows on an iPod in /opt/mm/data/ipodlogo: [width u16][height u16][row bytes u32], little endian, then RGB565 (little endian) rows; bmw_310_168.logo holds a 206 x 168 picture, the round logo on a light grey ground. Its round logo is found by its dark outer ring (the bounding box of the dark pixels), cut out as a circle (outside it transparent, the edge smoothed) and scaled to size x size, 4 x 4 samples per pixel. 0 when there is no such file or no dark ring in it.


### `tel_mode`

"Maintain Bluetooth" unticked (wired): telephony and its microphone only at the car's NAD rate, 8 kHz mono (16 kHz with nad-16k), so the voice needs no resampling on its way to and from natp. Ticked: 8 / 16 / 24 kHz as before. Wireless keeps its Opus formats.


### Near ``

"Maintain Bluetooth" unticked: the car's own Bluetooth address too (nbt_knob reads it from 204C into /fs/ram3/nbt-bt-own-addr), after ours, so the iPhone takes the car's Bluetooth for this CarPlay car and leaves it while CarPlay runs, as with a car that has CarPlay built in. CAR-INPUT(bt-own-id): whether the iPhone then leaves it, and whether wireless CarPlay still finds the bridge board afterwards. The package file carplay.no-car-btid leaves it out.


### `bp_set`

the initial UI and map appearance: automatic (0), so the iPhone follows setNightMode (see airplay_night_poll); the keys ChairPlay sends, written here again


### Near `if (st[0] == 1)`

M1 -> M2: salt and B


### Near `} else if (st[0] == 3)`

M3 -> M4: the proofs


### Near `} else if (st[0] == 5)`

M5 -> M6: Ed25519 identities


### Near `if (st[0] == 1)`

M1 -> M2


### Near `} else if (st[0] == 3)`

M3 -> M4: the iPhone proves it is the paired one; control keys


### `auth_setup`

MFi authentication: {1, the iPhone's X25519 key} -> our key, the chip's certificate, its signature of SHA-1(our key | the iPhone's key) encrypted with AES-128-CTR (key and IV from the X25519 secret)


### `airplay_request_ui`

the iPhone is asked to show one of its CarPlay apps by its URL ("mobilephone:" for Phone, "maps:" for Maps; none: CarPlay's home). What is known: requestUI is one of the commands the iPhone accepts from the head unit (iOS 27's carEndpoint_processEventCreatingResponse, github.com/luka-dev/mib2q-carplay-rgi, docs/cluster-and-rgi/ THIRD_PARTY_NAV_APPS.md), but nothing public gives its parameters; showUI {uuid, url} is documented there and in ChairPlay (GPL-3.0, upstream AirPlaySession.showClusterUrl), though only seen for the cluster display.


### `COLOR_SCHEME_FILE`

Night mode. The iPhone is told with the command setNightMode {params: {nightMode: bool}} on the event connection, once it is up and whenever the value changes (checked once a second, airplay_night_poll from nbt_carplay's watch thread), as ChairPlay (GPL-3.0, upstream AirPlaySession setNightMode: a pending value sent when the event channel is ready) does; /info declares the automatic UI and map appearance it needs (the display's uiAppearance* / mapAppearance* keys).


### `ntp_now`

Our NTP time (timing answers, /feedback): CLOCK_MONOTONIC, started at the wall clock's value the first time it is read, so it still reads as an NTP date and runs on without a jump.


## screen/annexb.h


### Overview

```
A header of its own so that it can be checked on a PC (screen/test_annexb_host.c). Two bounds the conversion did not have
, both only reachable by a frame no iPhone sends:
  - a NAL length close to 2^32 made "position + length" wrap around and pass the "fits in the frame" test, and the
    copy then ran far past the frame;
  - with 1-byte NAL lengths every NAL unit of one byte grows from 2 to 5 bytes, more than the output buffer of twice
    the frame allows for from about 260 KB on (4-byte lengths, what the iPhone uses, never grow; 2-byte lengths grow
    by less than twice).
What does not fit or does not add up ends the conversion: the NAL units before it are kept, as before.
```


## audio/audio.c


### Overview

Streams (SETUP): 100 main (audioType media, default, alert, telephony, speechRecognition), 101 alternate (navigation prompts), 102 main buffered (media, wireless). Each is RTP over UDP: a 12-byte header, the payload sealed with ChaCha20-Poly1305 (AAD = header bytes 4..11, nonce = 4 zero bytes + the packet's last 8 bytes): big-endian LPCM (wired), or over Wi-Fi one AAC-LC access unit (102) / one Opus packet (100, 101), decoded with audio/codec.c. Here: decrypted, decoded, converted to the mix rate (g_rate, below) in stereo and queued as "media" (100 / 102 media) or "prompt" (the rest). Outputs, as Android Auto's (aa_media_out): media and, while the car's source is ours (f6), the prompts on the main output (input_stereo_1, music ducked under them); while another source plays, the prompts go to the prompt output (input_stereo_3) over connection b8, which nbt_knob builds while /fs/ram3/nbt-aa-prompt exists and reports with /fs/ram3/nbt-aa-prompt-ready. --audio-dump DIR: each stream also as a WAV file as it came (before conversion). The telephony stream also goes, 48 kHz mono, to shared memory for the car's own call audio (calls/callshm/callshm.h).


### `g_rate`

The mix rate. The main output on input_multich_0 (f3) only takes 44.1 kHz, and the iPhone sends music and prompts at 44.1 kHz when both rates are offered. With the mix at 48 kHz that sound went through two linear interpolations, 44.1 -> 48 here and 48 -> 44.1 at the output, which costs the high notes. So with that output the mix runs at the output's 44.1 kHz: resample() and fill_multi() then hand every sample on as it came (host test audio/test_audio_rate_host.c), and a 48 kHz stream is interpolated once, as before. The file audio-resample in the package (Advanced: "Play CarPlay audio without resampling" unticked) keeps the mix at 48 kHz, as it was. Read at audio_start(), so a change counts from the next session. Not at this rate: the call ring in shared memory (CALLSHM_RATE) and the stereo outputs (STEREO_RATE); the times below given in samples (duck, fades, the gain's release) are 9 % longer at 44.1 kHz and the gain's crossover is at 230 Hz.


### `g_calls`

A call over CarPlay. The iPhone pauses and resumes its music for its own calls itself; while the call stream is open any music that still comes is not heard (taken from its queue, so none piles up).


### `SKIP_FILE`

After a pause key the queued music would play on (0.2-0.4 s, plus the car's output), and the iPhone still sends a little after it paused. So: the queue is dropped and arriving media ignored until the iPhone plays again (NowPlaying after it reported the pause, or a play key); if it does not report the pause within 1.5 s (the key did not pause), media is taken again (the iPhone also sends FLUSH on a pause). After next / previous: no request comes and nothing in the stream marks the new track; NowPlaying reports it after 0.6 s while the old one still arrives, and 2.5 s cut the new one's start. Stream 102 is buffered audio sent ahead by its audioLatencyMs (1000): the quiet lasts that long, or the milliseconds in /fs/ram3/nbt-cp-skip-ms (100-3000, read at each key: for tuning). A timestamp jump, if one comes, ends it earlier. Ignored packets are counted in the log; timestamp jumps, marker bits and control port packets are logged too. All of this only wireless (--wireless): over the cable the media is LPCM sent as it plays, and pause / next / previous behave as before.


### `REORDER_N`

Wireless stream 102 (buffered AAC-LC over Wi-Fi) frequently delivers UDP RTP packets out of order by 1..12 packets. Without a sequence reorder buffer, late packets were fed backwards into FAAD2 and played scrambled. Hold missing gaps up to 200 ms before advancing (or flush early if the decoded queue runs low) so packets are decoded in exact sequence order.


### Near `if (s->dec)`

AAC-LC / Opus: s->rate and s->channels become the decoder's output


### `pthread_mutex_lock`

Fresh wireless media stream (after >7 s pause TEARDOWN -> SETUP): clear any leftover QUIET_PAUSE and arm a one-shot 500 ms startup preroll so iOS's 300..500 ms post-SETUP gap does not cause an initial hiccup.


### `audio_key_ms`

Music after the iPhone's call: iOS pauses it for the call and resumes it itself, but the YouTube app sometimes stays paused. So if the music played when the call began, an explicit Play (media HID 1: nothing happens if it plays already) goes 2 s after the call's end unless it plays again by then. five calls: after outgoing ones that Play worked; after incoming ones it was ignored twice (2 s and 4 s), and once the iPhone resumed the music and paused it again 0.6 s later; the driver's play / pause (the HID's play and pause together) 20 s later worked. So the tries go on longer, 2, 4, 7, 10 and 15 s after the end, the first a Play, the later ones the driver's play / pause (sent only while the iPhone reports paused, so it plays), each only while not playing, and none after a media key of the driver's (audio_key_ms) since the call's end.


### `MULTI_RATE`

the outputs F3: our music plays as main source f3, iDrive's Online Entertainment 1, instead of f6 (in cars with rear-seat screens f6 belongs to the rear and the car refuses it, so no music). f3 plays io-amp input input_multich_0, which takes 8 channels, 16-bit, 44.1 kHz: left on channel 0, right on 1, zeros on 2..7, in 4096-byte buffers (256 frames, 5.8 ms; 11 in flight = about 64 ms of reserve, 3 if the input refuses 11). Only the first program to open that input is heard: it is opened at the session start and kept open, and nbt_knob asks for f3 only once /fs/ram3/nbt-aa-out-open says so. The mix runs at this output's rate (g_rate, above); with audio-resample it stays 48 kHz stereo and takes one linear 48 -> 44.1 kHz step at this output. The car accepts f3 without OE coding.


### `GAIN_FILE`

```
"Audio gain": audio-gain in the package,
in dB (-24 .. +24 in 3 dB steps; none = 0 dB, the level as before), plus /fs/ram3/nbt-aa-gain in RAM while the
driver turns the gauge (polled every 50 ms outside the audio threads for real-time feedback). It scales the mixed
output (media and prompts, not calls, which go through the car's own call path) at once.

Stereo-linked 2-band loudness maximizer:
  - Below / at 0 dB: pure linear scaling with 20 ms click-free smoothing (0.00 dB flat, 0% distortion).
  - Above 0 dB: a pure look-ahead peak limiter cancels out positive gain on mastered music whose peaks already sit
    near 0 dBFS (G * CEIL / (peak * G) == CEIL / peak). Splitting into bass (< 250 Hz) and mids/highs (> 250 Hz)
    via an exact 2nd-order Linkwitz-Riley crossover (LP + (-HP) = exact 0.0000 dB flat all-pass), compressing each
    band stereo-linked at 2:1 above threshold with instant attack / 40 ms release, applying smooth tanh saturation
    per band (20k bass / 24k highs) and a -0.34 dBFS (31500) output ceiling raises perceived loudness cleanly at
    every +3 dB step from 0 to +24 dB while cutting bass-on-vocal intermodulation distortion ~8-15x compared to a
    wideband waveshaper.
```


### `LIM_CEIL`

-0.34 dBFS headroom for 48 -> 44.1 kHz resampler + DAC


### `rate_step`

An output at another rate than the mix: the stereo mix linearly to the output's rate, taken 64 frames ahead; at the mix's own rate (pos stays 0) every frame as it is. The main output on input_multich_0 (f3) takes 8 channels (L, R, 6 zeros) at 44.1 kHz; the prompt output is stereo at 48 kHz.


### `main_wanted`

input_multich_0 is shared with Music Collection (HDD) / CD / USB and io-amp only plays the first client to open it. Keep it open only while f3 is active or nbt_knob is switching to f3 (OUT_WANT_FLAG), so HDD playback is never muted.


### `q_init`

Wireless stream 102 has 140..180 ms Wi-Fi / track-load jitter after song changes: 250 ms steady prebuffer prevents post-skip underrun chatter (500 ms one-shot on fresh SETUP absorbs iOS's startup gap), while a 1.2 s -> 0.45 s hysteresis trim keeps CarPlay screen pause/skip latency bounded without per-packet ring wrap.


## airplay/bplist/bplist.c


### Overview

Format: "bplist00", the objects, a table of their offsets, a 32-byte trailer {6 unused, offset size, reference size, object count (8), top object (8), offset table start (8)}. Object markers: 08/09 false/true, 1n integer of 2^n bytes (1, 2, 4 unsigned; 8 signed; 16 = 128-bit), 2n real, 4n data, 5n ASCII string, 6n UTF-16BE string, An array, Dn dictionary (keys, then values); n = 15: the count follows as an integer object. As xcertplay's encoder, negative integers are written as reals. Strings outside the BMP (an emoji in an iPhone's name) are UTF-16 surrogate pairs <-> 4-byte UTF-8 both ways; a count larger than the data it describes, and more than BP_MAX_OBJECTS objects (shared references are decoded each time they are used), make the plist unreadable instead of overrunning a buffer or expanding without end. Host test: airplay/bplist/test_bplist_host.c.


### `refs`

e->o may have moved: indexed again


### Near `const unsigned long long c = be(d->b + *p + 1, bytes);`

a 64-bit count cut to 32 bits made `p + count` wrap (0xFFFFFFFF -> malloc(0) + 4 GB copy); no count can exceed the data it describes


### `utf16_string`

object(): a UTF-16BE string (marker low nibble `low`, data from p) to UTF-8; a surrogate pair -> 4 bytes (as many as its two units would take)


## calls/callplan/callplan.h


### Overview

```
Pure logic, no I/O (host test: calls/callplan/test_callplan_host.c); calls/calls.c feeds it and carries out what it returns. Written for
this repository after the description in the car knowledge base:

IDLE -> RING_PREP -> RINGING -> ANSWERED -> UP_PREP -> ACTIVE -> IDLE

- ringing (incoming), idle: RING_PREP, MIC_HOLD (our microphone and its scenario released first) and SHOW (CarPlay
  on screen); once the microphone is down, or after CP_MIC_RELEASE_CAP_MS: RINGING, RING_UP
- connecting / active while ringing: RING_DOWN (the ring stops at once, the BMW order); UP_PREP if the telephony
  stream is open already, else ANSWERED
- the telephony stream opens: UP_PREP (MIC_HOLD for a call dialled out, RING_DOWN if it still rang); microphone down
  or the cap: ACTIVE, CALL_UP
- disconnected while ringing / answered: down, MIC_FREE. Once UP_PREP / ACTIVE, "disconnected" alone does not end
  it (a second call keeps the stream): the telephony stream's end does (CALL_DOWN, MIC_FREE); still open
  CP_DISCONNECTED_STUCK_MS after "disconnected": down anyway. ANSWERED without a telephony stream for
  CP_ANSWERED_NO_AUDIO_MS: back to idle
- a second call: its ringing and its end are ignored while a call is up (the iPhone's waiting tone is in the
  telephony stream); when it becomes the active one, the paths stay and belong to it
- a path that fails to come up: its DOWN (undoing what came up) and MIC_FREE; no new try until the call is over. The
  sound then goes where it went before this mode: the media mix (never silent)
- a telephone connection of someone else (foreign, from nbt_knob): everything down at once, nothing up while it lasts
```


### `callplan_state`

direction: 1 in, 2 out, 0 not known


## calls/callshm/callshm.h


### Overview

nbt_carplay -> libnbt_a2i_shim.so: the CarPlay call's sound, for the car's own call audio.

During a call the car's hands-free engine (natp, /opt/speech/bin/natp) writes the call's sound to the io-amp input input_stereo_4, which the call connection (090) plays. With the iPhone's call on CarPlay that sound is silence. nbt_carplay puts the CarPlay telephony stream here (48 kHz mono, a ring in shared memory); the shim, loaded into natp in place of liba2i_client.so (by boot.sh, apps/boot/nbt-aa-boot.sh), writes it into channel 2 (the downlink to the amplifier) of natp's input_stereo_4 buffers while it is fresh; channel 1, the Bluetooth uplink, is natp's.


### `MICSHM_NAME`

The other way: the car's microphone as natp captures it. The shim copies natp's capture buffers here; audio/mic.c takes them while its own capture gets nothing.


### `up_rate`

version 2: natp's own uplink during a CarPlay call. natp.cfg: output_multich_0 carries microphone 2, microphone 1, a reference (unused on the NBT) and the Bluetooth downlink; natp writes the Bluetooth uplink (both microphones, echo cancelled against that downlink, noise reduced) to input_stereo_4 channel 1, and the downlink for the amplifier to channel 2. The shim puts the CarPlay call's sound into the downlink channel of natp's capture and copies channel 1 of what natp writes here; audio/mic.c sends it to the iPhone while it comes.


## util/util.h


### Overview

The car sets its wall clock while running: a timed wait against CLOCK_REALTIME (the default of a condition variable) then ends far too early or far too late. A condition variable made with cond_init_mono() waits against CLOCK_MONOTONIC, and its deadlines come from deadline_mono(); the two always go together. A header of its own, as in the GPL fork of this code ("Modified by OrpheeGT", which made the same move): carplay.h is also included after lwIP's socket headers, and lwIP's port (lwip_port/sys_arch.c) uses these too.


## audio/codec.c


### Overview

Over Wi-Fi the iPhone sends media as AAC-LC (stream 102) and the rest (Siri, navigation, telephony) as Opus, and wants the microphone as Opus (xcertplay's wireless table, AudioQualityProfiles / CarPlayAudioFormats). Each RTP payload is one access unit / one Opus packet. Decoders: FAAD2 2.11.2 (GPL-2.0-or-later) for AAC-LC, with the AudioSpecificConfig of the format (object type 2, the rate's index, the channels); libopus 1.5.2 (BSD-3-Clause), decoding at 48 kHz (as xcertplay) and encoding the microphone (VoIP, 20 ms, 48 kbit/s up to 24 kHz). Format bits (APAudioFormatIndex): LPCM 2-11 (8-44.1 kHz mono / stereo), 14 / 15 (48 kHz), AAC-LC 22 (44.1 kHz stereo) / 23 (48 kHz stereo), Opus 28 / 29 / 30 (16 / 24 / 48 kHz mono); AAC-ELD (24-27, 31, 32, 43) not taken.


## airplay/crypto/crypto.c


### Overview

pad = 384 bytes.


## link/iap2/iap2.c


### Overview

```
As nbt_carplay_probe (identification accepted, authentication succeeded with the 2.0B chip,
CarPlayAvailability came), then as xcertplay's wired control client: PowerSourceUpdate, the subscriptions,
StartHID (media playback remote), and CarPlayStartSession (4301: our IPv6 address on the NCM link, the AirPlay port,
our MAC, our Ed25519 key, the source version) for each CarPlayAvailability (4300). The iPhone then connects to the
AirPlay receiver (airplay/airplay.c). NowPlayingUpdate (5001) gives the playback state for nbt_knob
(/fs/ram3/nbt-aa-media: 2 playing, 3 paused).
The instrument cluster's lists: the call's number and name, the signal strength, the
iPhone's recent calls and favourites, the track playing go to RAM files (see "for the cluster" below), and nbt_knob's
commands (/fs/ram3/nbt-cp-cmd: dial a number, reject / end the call) to the iPhone.
Link layer: marker FF 55 02 00 EE 10 and a SYN from us; packets FF 5A, length, control (80 SYN, 40 ACK, 10 RST),
sequence, acknowledgement, session, header checksum, payload, payload checksum. Session 10 carries the control
messages: 40 40, length, id, parameters (length, id, data; groups nest).

Three kinds of link (one iap2_run each, several may run at once):
  wired      the carkit service; we send marker and SYN, no acknowledgements (retransmission timeout 0)
  Bluetooth  RFCOMM through the bridge board (docs/WIRELESS-BRIDGE.md), as xcertplay's wireless client: our marker
             until the iPhone answers with its own, then our SYN; acknowledgements on (4 s retransmission, 500 ms
             acknowledgement timeout, 4 outstanding): we acknowledge every packet and send no more than the
             iPhone's window. Identification with the Bluetooth (17) and wireless CarPlay (24) transports instead of
             USB, no power; the iPhone asks for the Wi-Fi (5702) and gets the board's access point (5703, again
             after DeviceTransportIdentifierNotification 4e0e); CarPlayStartSession carries the Wi-Fi group (1)
  tunnel     the AirPlay stream 130 (airplay/airplay.c) after the iPhone came over Wi-Fi: as wired (marker and SYN from
             us, no acknowledgements), with the wireless identification
```


### `PHONE_SENT`

The cluster's messages: StartListUpdates / ListUpdate (the iPhone's recent calls and favourites), InitiateCall, EndCall and StopListUpdates. In Apple's iAP2 message catalogue (also listed by ChairPlay, GPL-3.0, which does not use them). the lists' parameters see start_lists. Should the iPhone reject the identification with them, it is sent again without them (l->basic) and CarPlay starts as before.


### `send_identification`

IdentificationInformation (1D01) as the probe's (accepted on the car): identity strings, the messages we send and take, power, an external accessory protocol, English, the USB host transport (the NCM control interface) and a media playback HID remote. Wireless (xcertplay's wireless identification): no PowerSourceUpdate but the Wi-Fi configuration (5703) sent, the wireless messages (4e0d, 4e0e, 5702) taken, no power, the Bluetooth transport (the board's address) and the wireless CarPlay transport (the access point's name)


### `prm_u16`

A route guidance display: without one in the identification the iPhone accepts 5200 but never sends 5201 / 5202. Group 30: 0 identifier, 1 name, 2..5 the longest road / destination / road-after / description text, 6 how many manoeuvres it keeps.


### `start_lists`

StartListUpdates (4170), with the parameter numbers two Audi CarPlay projects use and got the iPhone's lists with, Bluetooth off (luka-dev's mib2q-carplay-rgi tel_hook.c and ProManiFest2122's mhi2-k3346-carplay-vc k3346_tel.c, both GPL-3.0; the numbers only, this code is ours): 1 the recent calls' properties (0..9: index, number, name, label, address book id, service, type, time, duration, occurrences), 3 at most 25 (iOS gives 12 in CarPlay), 4 combine (1), 6 the favourites' properties (0..5), 8 at most 0 (iOS's own limit). the numbering remembered from Apple's specification before (properties 0 / 3) got no answer at all. Once more 10 s after the start (iap2_run) unless a ListUpdate came.


### `text_of`

```
 NowPlayingUpdate: the media item (0: title 1, ...) and the playback (1: status 0, elapsed ms 1, queue index 2).
A new track (another title or queue index, or an elapsed time near 0) ends the quiet after next / previous
for the cluster
RAM files, each written whole (name.tmp + rename), one line each:
  /fs/ram3/nbt-cp-nowplaying   title, artist, "queue index (0-based) queue count"
  /fs/ram3/nbt-cp-call         "status direction" (as CallStateUpdate), number, name
  /fs/ram3/nbt-cp-signal       the signal strength (CommunicationsUpdate, 0..5)
  /fs/ram3/nbt-cp-recents      one line per call: type (i incoming, o outgoing, m missed, ? not known) TAB number
                               TAB name; /fs/ram3/nbt-cp-favourites: "f" TAB number TAB name
Texts: tabs and line breaks become spaces.
```


### `g_call_status`

CallStateUpdate (4155): Status 2 = 0 disconnected, 1 sending, 2 ringing, 3 connecting, 4 active, 5 held, 6 disconnecting; Direction 3 = 1 incoming, 2 outgoing. The steering wheel's phone button answers or ends over the telephony HID (input/input.c). Each parameter's length is checked: an update with an empty Status read the byte after it, which can look like 0 = disconnected and ended a ringing call here; Status and Direction also shared one length. An update whose Status is empty, missing or not one of the seven is ignored: the state stays as it was. An empty Direction is "not known". The GPL fork of this code ("Modified by OrpheeGT") fixed the same.


### `enum`

ListUpdate (4171), numbered as the projects named at start_lists: 0 the recent calls available, 1 one recent call (group: 0 index u16, 1 number, 2 name, 6 type 1 received / 2 dialled / 3 missed), 2 their count (u16); 5 the favourites available, 6 one favourite (0 index, 1 number, 2 name), 7 their count. A list may come in several updates: the count sets its length, each entry goes to its index (as those projects merge it). Each list is written whole after every update that touched it; the first entry of each list is logged with its parameters.


### `commands`

```
 nbt_knob's commands for the iPhone (/fs/ram3/nbt-cp-cmd, one line; taken by the first link that reads it):
  dial <number>   InitiateCall (415a): 0 type 0 (a destination), 1 the number, 2 service 1 (telephony)
  end             EndCall (415c): 0 the call's UUID, 1 action 0 (end / decline)
  redial          InitiateCall (415a): 0 type 2 (redial)
Checked every loop round (at most 300 ms) on a link that has started, never with the basic identification.
```


### `NAV_STATE`

The iPhone's route guidance for the instrument cluster: the same nav.state as oneplus_native writes for Android Auto (read by nbt_cluster). 5202 = one manoeuvre of the route (1 index, 3 type, 4 road after it, 10 other roads' angles, 11 exit angle clockwise from straight on: 90 = right, -90 = left); 5201 = the state (1: 1 = guiding, 6 = proceed to route), the distance to the next manoeuvre (10 metres, 11 text, 12 unit: 0 km, 1 mi, 2 m, 3 yd, 4 ft) and the coming manoeuvres' indices (13). 5204 = one lane picture (1 index, 2 per lane: 1 status, 0 = not to take, 2 angles, 3 the angle to drive); 5201 names which one to show (16 index, 18 showing). nav.state's roundabout angle is Android Auto's (90 right, 180 straight on, 270 left), so 180 - the iPhone's.


### `nav_type`

iAP2 manoeuvre type -> Android Auto's (as nbt_cluster draws it)


### `lane_shape`

an angle (clockwise from straight on) -> the lane arrow's shape in nav.state


### `units`

-> nav.state: km, mi, m, yd, ft


### `send_syn`

our SYN: version 1, 4 outstanding, 65535 bytes, retransmission and acknowledgement timeouts, retransmissions, cumulative acknowledgements, then the sessions: control (10, v2), external accessory (11), file transfer (12, v2). Wired and tunnel: no acknowledgements; Bluetooth: 4000 ms, 500 ms, 4, 3 (xcertplay)


### Near `if (GUIDING && ms_now() - g_rg.written > 5000)`

nbt_cluster shows the guidance only while nav.state is younger than 15 s; the iPhone sends nothing while nothing changes (standing at a light), so the file is written again every 5 s


## input/input.c


### Overview

nbt_knob writes one line per event into input.fifo, as for Android Auto: "R 65536 <delta>" (turn) and "K <Android key code> <1 down | 0 up>". Here they become HID reports over AirPlay's event connection: turn -> knob wheel (one report per step, then a rest report); NBT_KNOB_INVERT / --knob-invert turns it around tilt up / down / left / right (19-22) -> knob y -127 / +127, x -127 / +127 for TILT_MS, then rest (a nudge) push (23) -> knob select held while pressed; BACK (4) -> knob back; HOME (3) -> knob home media keys: PLAY_PAUSE 85, PLAY 126, PAUSE 127, NEXT 87, PREVIOUS 88 -> the media HID (1 play, 2 pause, 3 play/pause, 4 next, 5 previous; then 0); wireless, a pause while music plays also drops the queued music and ignores what still comes until the iPhone plays again (audio/audio.c), so it stops when pressed; next / previous likewise for the iPhone's audio lead voice (84, the long press of the steering wheel button) -> Siri phone button (79, HEADSETHOOK; Android Auto drops it) -> the telephony HID (then 0): hook switch while a call rings or is held (answer / resume), drop while one is dialled or active (end); without a call nothing. Not while the car's own telephone has the call (nbt_knob: /fs/ram3/nbt-aa-call while its call connection is up): then iDrive answers / ends it over Bluetooth on the same button


### `enum`

A tilt is the knob at the end of its travel for a moment. X and Y are absolute axes of -127..127 (KNOB_DESCRIPTOR), and iOS takes the middle tenth of such an axis as rest (IOHIDFamily, IOHIDEventDriver.cpp: kDefaultPreferredAxisRemovalPercentage, -12..12 here), so a value of 1 never leaves the middle. TILT_MS: the end of the axis for 80 ms, then rest, is the pattern reported as working in a car (the public st1ng/nbtevo-carplay-advanced, src/pinch.c, an NBT Evo with the same X / Y descriptor: +-1 "moved nothing" there); why 80 ms and not less is not said there. The focus moves in all four directions. The wait is in the thread that reads input.fifo, so a key right after a tilt is sent up to 80 ms later; tilts come from a hand, a few a second.


### `input_thread`

A line longer than the buffer (nbt_knob's are under 50 bytes) is skipped up to its end and the lines after it are read as usual.


## link/lockdown/lockdown.c


### Overview

Multiplexor (usbmux version 2, as LIVI / xcertplay): frames {protocol, length, 0xfeedface, our sequence, the last one received} (big-endian), first {0, 20, 2, 0, 0} raw (version 2, answered the same), then a setup frame (protocol 2, one byte 7). Protocol 6 carries a small TCP {source port, destination port, seq, ack, 0x50, flags, window, 0, 0}; lockdown listens on 62078. Lockdown messages: a 4-byte big-endian length, then an XML plist. Pairing (the iPhone asks "Trust This Computer?" once): a root key and certificate (CA), a host key and certificate and a certificate for the iPhone's own key, all RSA-2048 (made once: 12-24 s on the car), kept in the state directory (pair-*). StartSession turns on TLS (the root certificate and key as our identity); StartService com.apple.carkit.service gives the port of the carkit service, TLS too, over which iAP2 runs (link/iap2/iap2.c).


### Near `if (g_mux.u->mux_in.errs && g_mux.u->mux_in.err_status != g_`

diagnostic: usb_xfer gives a read that ended with an error status and no data back as "nothing came", so a failing pipe looked like a silent iPhone here. Said at the first such read and when the status changes; how many there were is in usb_close's line


### `stream_free`

The TLS contexts of a stream are freed. A stream that never had TLS (tls_made 0, also a zeroed one) is left alone.


### `stored_key`

A key of the pair record: the stored one, else a new one that is stored at once. Making one takes 6 to 56 s on the head unit, so they are stored at once and not only after "Trust": an iPhone that drops off USB during those seconds (after about 10 s) would otherwise never get as far as the trust question. The keys do not depend on the iPhone; pair_load() still asks for pair-done, so stored keys alone are not taken as a finished pairing.


## audio/mic.c


### Overview

The iPhone gives its microphone port in the main audio stream's SETUP and takes RTP packets as the audio it sends: 12-byte header (the payload type mic_start is given: 100, airplay/airplay.c), big-endian LPCM sealed with ChaCha20-Poly1305 (key "DataStream-Input-Encryption- Key", AAD = header bytes 4..11, nonce = 4 zero bytes + a 64-bit little-endian counter, which follows the tag). Captured as Android Auto's aa_mic does: A2I endpoint /output_multich_0, 22050 Hz, 4 channels (the plain NBT's microphone bus); channels 0 and 1 averaged, resampled to the iPhone's rate, amplified (NBT_MIC_GAIN, default 4). Wireless: the iPhone asks for Opus (mono, 16 / 24 / 48 kHz): each packet is one 20 ms Opus frame (audio/codec.c). /fs/ram3/nbt-aa-mic exists while it runs (nbt_knob: the car's own source is muted meanwhile). Nothing for 1.5 s: closed and opened again. It is the car's hands-free engine natp that holds it, when it opened it first for the call: with libnbt_a2i_shim.so in natp its capture is copied to shared memory (calls/callshm/callshm.h) and taken from there whenever it comes; ours otherwise. During a CarPlay call natp's own uplink comes first (calls/callshm/callshm.h: echo cancelled against the call's sound, noise reduced, as over Bluetooth; NBT_MIC_HF_GAIN, default 1); MIC_RAW_FLAG: not taken (the shim does not copy it). The CarPlay-only call mode: while its call plan holds the microphone (from the ringing / the telephony stream to the end of the call) our own capture is closed and Siri's scenario not asked for (MIC_HOLD: the router serves a capture bus to its first reader only, and natp's call scenario needs the microphones); the iPhone gets natp's uplink from the call path's /output_mono_3 instead (echo cancelled, noise reduced, at the NAD rate; NBT_MIC_HF_GAIN), and 20 ms of silence whenever nothing came for 40 ms (the iPhone must get a steady stream, or the far end hears nothing). When the plan lets go (MIC_FREE: the call is over, or its path failed and the call plays in the media mix), our own capture opens again.


### `mode`

A call: natp first. So for a call our capture opens only after up to 1.5 s without natp's capture (a call only over CarPlay: no natp).


### Near `if (!g_call && prepro_on && !tel_mic_held())`

Siri (not a call): natp's noise-reduced microphone if nbt_knob gets handsfreed's AmxServerRecognition scenario for it. We ask with SIRI_MIC_WANT and wait up to 0.8 s for SIRI_MIC_OK; our raw capture must not open first (one reader per bus: natp's scenario would get nothing).


## net/ncm.c


### Overview

nbt_carplay: the iPhone's CDC NCM network link (step a): NTB16 blocks <-> Ethernet frames <-> lwIP.

In the CarPlay USB configuration the iPhone offers a CDC NCM function. CarPlay runs over IPv6 link-local addresses on it: ours is made from the MAC address (the NCM descriptor's iMACAddress, as xcertplay uses it), and we tell the iPhone that address in CarPlayStartSession. Frames travel in NTB16 transfer blocks (one Ethernet frame per block from us, as xcertplay / LIVI; a block of a multiple of 512 bytes gets one pad byte so it ends with a short USB packet). Incoming blocks are cut into frames and handed to lwIP. --pcap FILE writes every frame both ways (Wireshark). Outgoing blocks are queued by lwIP's thread (link_output, under lwIP's core lock) and written to USB by a sender thread: a slow iPhone delays only its own frames, not lwIP's timers, ACKs and other sockets. A full queue drops the frame (TCP sends it again). link_output wrote to USB itself, inside lwIP's thread, waiting up to 1 s per frame. From the GPL fork of this code ("Modified by OrpheeGT").


### `link_output`

lwIP -> queue: one frame in one NTB16 block


### `sender`

queue -> USB, in order. The slot being sent stays out of link_output's reach until it is done.


## net/lwip.c


### Overview

nbt_carplay: sockets on the iPhone's NCM link, through lwIP (in this process; the car's own network stack is not touched).


## screen/screen.c


### Overview

The iPhone connects to the port we gave in SETUP (stream type 110) and sends messages of a 128-byte header (u32 LE body size at 0, opcode at 4) and a body: opcode 1 = the codec configuration (avcC: SPS and PPS), not encrypted; opcode 0 = one frame, ChaCha20-Poly1305 with the header as AAD and the frame counter as nonce, NAL units with 4-byte (avcC) lengths. Written to the FIFO as Annex B (start codes), SPS / PPS before each key frame, and an access unit delimiter after each frame, so nbt_decoder decodes it at once (as oneplus_native does for Android Auto). --dump FILE keeps a copy of what goes into the FIFO (plays with ffplay). A still screen gets no frames, and nbt_decoder hides its window after decoder.stale ms (5000) without a picture: after 3 s without a frame a key frame is asked for (forceKeyFrame), at most every 3 s. screen_last_message(): when the last message came; wireless, nothing for 10 s means the iPhone left (main.c). Page not on screen: the frames are not decrypted and not written, so nbt_decoder decodes nothing. Back on screen a key frame is asked for (every second until it comes) and the frames go to the FIFO again from it.


### `g_silent`

diagnostic: nothing at all from the iPhone (not even the empty message of every second). Everything that asks for a key frame or notices the page's return runs only after a message, so a silent iPhone would never be asked again; this entry shows whether that happens.


## calls/calls.c


### Overview

nbt_carplay: the CarPlay-only call mode ("Maintain Bluetooth" unticked in iDrive's Advanced settings).

boot.sh decides the mode once per boot (/fs/ram3/nbt-cp-bt-mode "on" / "off", from maintain-bt-on in the package). "on": the iPhone stays the car's Bluetooth telephone. "off": the iPhone is not the car's Bluetooth telephone during CarPlay (nbt_knob, selection 00), and its calls are played the car's own way: the ring through the ring connection 093, the call through natp's NAD links and the call connection 090. Telephony rate: the car's NAD links run at 8000 Hz mono, 16 bit; in the "off" mode the iPhone is offered telephony (and its microphone) at that rate only, so the voice needs no resampling. CAR-INPUT(nad-16k): whether the NAD links also take 16000 Hz is not known (NOT PROVEN in the knowledge base); NBT_NAD_16K=1 or the package file nad-16k runs them at 16000 and offers 16 kHz instead, to try it. The runtime: the call plan (calls/callplan/callplan.c) gets the iPhone's call state (link/iap2/iap2.c) and its telephony stream's opening and end (audio/audio.c), and says where the ringtone ("alert") and the voice ("telephony") go: the ring / call path, nowhere while a path comes up, or the media mix as before this mode. One worker thread carries out what the plan returns, downs before ups, and is the only one that waits (on nbt_knob, on the audio manager). With nbt_knob (it holds the audio manager's DSI client): TEL_WANT "<ring | scenario | call> <counter>" (rewritten every second while wanted: nbt_knob drops it when the counter stops), TEL_HAVE "<what> <waiting | ok | failed> <counter>" (the counter of the want it answers: an older answer is never taken) or "none <counter>" back. Ring path (connection 093; the knowledge base's section 3): /input_stereo_4 (44100 Hz, 2 channels) opened FIRST (the focus wakes the car's ring player, which opens the same input, and the router serves its first writer only), then nbt_knob takes the focus (0x80, 0x01). The ringtone (the "alert" stream) resampled to 44100 goes into channel 2; channel 1 is the Bluetooth chip's uplink and stays silent. Down: the stream closed, then the focus released. Call path (connection 090): see "call path" below.


### `CALL_FRAME`

call path (connection 090; the knowledge base's section 4) nbt_knob adds natp's scenario AmxHandsfree_NAD (want "scenario"); then the NAD links, the telematics unit driver's scheme, at the NAD rate (8000 Hz, mono, 16 bit; 4 packages of 128 bytes, one 64-sample frame per write; client timeout 150 ms; the capture cookie 0x0ABABABA at both ends): /input_mono_3, playback: the far end (also natp's echo reference). The first GetBuffer answers "no buffer": Start. Primed with 4 + 10 frames as fast as they are taken, then one frame per 64 samples on an ABSOLUTE clock (t0 + k frames): the server never throttles a writer (unpaced it takes 30x real time and the voice is lost). Fed from a jitter buffer between the iPhone's bursts and that clock: CALL_JB_MS long, taken from once CALL_JB_START_MS are in, trimmed back to that above CALL_JB_TRIM_MS (clock drift), silence for gaps (then it fills up again). CAR-INPUT(jitter-values): the values are the knowledge base's, provisional here; NBT_CALL_JITTER="start,trim" (ms) overrides them. 50 failed writes in a row: dead. /output_mono_3, capture, after the priming and before the focus: natp's uplink, echo cancelled and noise reduced, for the iPhone's microphone (tel_uplink_read). A GetNotification that fails means the handle is dead: it is never called again on that handle (a stale buffer would be freed otherwise). then nbt_knob takes the focus (0x15, 0x01) (want "call"): the car builds 090, mutes the radio, shows its phone call volume. Either handle dead, or a step not done in time: the call path goes down and the voice plays in the media mix until the call ends. Down: /output_mono_3 Stop + Close FIRST (an eCall / telematics call needs that bus, served to its first reader), the writer stopped, /input_mono_3 Stop + Close; then nbt_knob releases the focus and removes the scenario.


### `CALL_JB_START_W_MS`

wireless (Wi-Fi to the bridge board, then the iPhone): its packets come less evenly than over the cable.


### `focus_at`

when the call focus came (090 built); 0 before. A link counts as dead only from CALL_DEAD_AFTER_UP_MS after it


### `tel_call_pcm`

the voice (S16 interleaved, `channels`, `rate`) into the jitter buffer at the NAD rate. Wired it comes at the NAD rate already. Wireless it is Opus decoded at 48000 Hz: taking every sixth sample would fold its 4..8 kHz into the band (a harsh voice), so from twice the NAD rate up each sample out is the mean of the ones it stands for (a simple low-pass); below that, linear interpolation as before.


### `A2I_ERR_TIMEOUT`

A2I codes seen in the car: 21 "timeout" (nothing there yet: the same handle may be asked again, no buffer was handed over), 22 "another thread stopped the transfer" (the playback stopped, right after our capture was started: started again, as after its first "no buffer")


### `CALL_UP_START_MS`

natp's uplink. the first GetNotifications time out (A2I 21) until natp runs, which is after 090; a timeout hands over no buffer, so the same handle is asked again: before the first sample until the call focus has been up for CALL_DEAD_AFTER_UP_MS (call_may_die; at most CALL_UP_START_MS + 8 s from the start, the focus request's 7 s included), after it within 1 s of the last samples. Any other code means the handle is dead (the knowledge base): never called again on it, the call path goes down. (Closing it and opening a new one, tried before, stopped natp's call chain for good.) The capture thread owns g_call.in until call_close joins it.


### `nrc`

a timeout: nothing there yet (natp not running before 090), the same handle asked again; before the first sample until the focus has been up CALL_DEAD_AFTER_UP_MS, after it for 1 s at most. Any other code: the handle is dead, never again on it


### Near `if (nad_open(&g_call.in, "/output_mono_3", 1) || g_a2i.start`

the capture first, then the playback: natp's own order. Ours the other way round (the knowledge base's order): the playback's transfer stopped the moment our capture started, natp never took it again, the call went back to the media mix


### `TEL_UI`

the controller's TEL key, or the PHONE key without a call (nbt_knob writes TEL_UI): CarPlay's Phone app instead of iDrive's Telephone menu, which has no phone in this mode.


## usb/usb.c


### Overview

```
1. wait for an Apple device; attach to one of its interfaces (the stock iPod stack may hold others)
2. if no configuration has both the USB multiplexor (ff/fe/02) and CDC NCM (02/0d): vendor request 0x52 (IN, value
   0, index 4, 1 byte); the iPhone re-connects with more configurations (a recent iPhone: 6; the 6th = PTP +
   Apple Mobile Device + Apple USB Ethernet + NCM)
3. select that configuration. The USB stack reported its interfaces only to the next connection on the car (the
   probe had to be run again): when they do not come within 3 s, connect to the USB stack again
4. attach to the multiplexor's interface and open its pipes there (through another interface's attachment every
   transfer failed with ENOENT); attach to the first NCM function's data interface, select its alternate setting 1
   and open its bulk pipes; the MAC address: the NCM function's iMACAddress string
Transfers wait for their completion callback (usbd_io returns at once). An unplug is seen by the removal callback.

The car's own iPod handlers: for every Apple device vdev-medialaunch starts "io-fs-media -dipod,transport=usb:
busno=B:devno=D..." and "io-audio -dipod busno=B,devno=D,...". With the iPhone
plugged in at boot they hold all three interfaces of its configuration 2 ("Resource busy"), so not even the CarPlay
request can go out; plugged in later, interface 2 stays free. When nothing can be attached, the two handlers of this
one device are ended (pidin arg, SIGTERM, then SIGKILL) and the attachment is tried again. After the CarPlay request
the iPhone re-connects and the launcher starts new handlers, which leave the multiplexor and NCM interfaces to us
(as on every run so far).

Wireless (--wireless, docs/WIRELESS-BRIDGE.md): instead of an iPhone the bridge board's USB gadget 1d6b:0104, one
configuration with one NCM function and nothing else; its NCM function is opened the same way.
```


### Near `static pthread_mutex_t g_m = PTHREAD_MUTEX_INITIALIZER;`

An iPhone that keeps re-connecting (it re-enumerates every ~2 s): every insertion stays in g_inst, also of a device number that is already gone again. Taking such an instance's "No such device" for the iPod handlers' "Resource busy" would end the car's iPod handlers of an old device number, which makes the iPhone re-connect once more. So: removed instances are marked and skipped, the first attach waits until the iPhone stopped re-connecting, and only a real "Resource busy" ends the handlers, those of the device that answered it.


### `ncm_parameters`

NTB parameters (GET_NTB_PARAMETERS 80) logged; the largest NTB the iPhone sends set to 16384 (SET_NTB_INPUT_SIZE 86), the read size known to work on the multiplexor's pipes. Before the data interface's alternate setting 1, as Linux's cdc_ncm.


### Near `if (n >= 28 && (get16le(p + 2) & 2))`

Without a format chosen a recent iPhone (iOS 27) sends blocks "ncmx" / "ncxr" (neither NTB16 nor NTB32), which ncm_input skipped: no frame ever came in. Linux's cdc_ncm chooses the 16 bit format (SET_NTB_FORMAT 84, value 0) whenever the device also offers 32 bit; with it the iPhone sends "NCMH".


### `g_closing`

Transfers are given to the USB stack WITHOUT a time limit, and the waiting is done here. With a limit the stack (io-usb) keeps a timer inside the transfer's memory; when this program ended while such transfers were still running (three readers with 1 s limits, always), the stack at times kept the timer of a transfer whose memory it had already released and crashed on its next timer tick - and with it the whole head unit restarted. So: no timers in the stack; a read that brings nothing in time stays with the stack and the next call goes on waiting for it; only a write that does not finish is aborted; usb_close() ends everything that is still running before it disconnects.


## usb/usb.h


### `usb_xfer`

one transfer (the pipe's status in p->status): out = data sent; in = up to n bytes into data; *actual: bytes moved. 0 = done, ETIMEDOUT, other


## util/util.c


### Near `#ifndef SAY_SITES`

The repeat limit. Three lines on the NCM receive path (net/ncm.c: overflow, bytes outside a block, block length) and the failed audio write (audio/audio.c) are printed once per transfer or per 20 ms for as long as their fault lasts, and the log is a file on the RAM disk. A call site is its format string (the pointer): it may print SAY_BURST lines at once and then one a second; a line over that is counted, and the site's next printed line ends with " (+N more)". The burst is there because many sites print several different lines within the same second (one per USB interface, one per iAP2 message). A fixed table, no memory taken; a site that finds the table full is not limited. Kept under g_log, which every line takes anyway: no further lock, and a counted line leaves it sooner than a printed one.


### Near `if (result > 0 && !g_cp_result)`

A look and a store, no lock (the signal handler calls this): when two threads, or one and the signal handler, note a reason at the very same moment, either of the two may stay. Both are then true reasons of the same end. (A compare-and-swap in one step is not there for the processor this is built for: i386, GCC 4.4.)


## lwipopts.h


### Overview

lwIP options for nbt_carplay: IPv6 only, one Ethernet interface (the iPhone's NCM link), sockets from several threads.


## sys_arch.c


### Overview

lwIP operating system layer for nbt_carplay: semaphores, mutexes, mailboxes and threads on POSIX threads.


### `sys_sem_new`

Timed waits (semaphores, a mailbox's arrivals) run on CLOCK_MONOTONIC: those condition variables are made with cond_init_mono() and their deadlines come from deadline_mono() (util/util.h, util/util.c).


## calls/a2i/shim.c


### Overview

Loaded into the car's hands-free engine natp in place of liba2i_client.so (boot.sh links it as /opt/speech/lib/liba2i_client.so, first in natp's LD_LIBRARY_PATH, before the starter launches natp). Every A2I_Client_* function goes on to the car's library (/opt/sys/lib/liba2i_client.so, loaded from a copy whose SONAME is changed so the run-time linker does not take it for this one). One change: while nbt_carplay has a CarPlay telephony stream (calls/callshm/callshm.h, fresh within 300 ms), channel 2 of the buffers natp writes to input_stereo_4 (the downlink to the amplifier, the call connection's sound) carries that stream instead of natp's own (silent: the iPhone's call audio goes over CarPlay, not Bluetooth); channel 1 (natp's Bluetooth uplink) is left as natp wrote it. When natp writes nothing there, a feeder thread plays it with natp's handle. Everything else, the car's own calls and voice dialogs, passes untouched. natp's microphone capture (/output_multich_0) is also copied to shared memory for nbt_carplay (calls/callshm/callshm.h); during the CarPlay call its sound also goes into the capture's Bluetooth downlink channel (natp's echo canceller), and natp's Bluetooth uplink is copied for nbt_carplay (calls/callshm/callshm.h). Log: /fs/ram3/nbt-a2i-shim.log. NBT_A2I_SHIM_TARGET: another endpoint than input_stereo_4.


### Near `for (i = 0; i < frames; ++i)`

The call's sound goes into channel 2 only, the downlink to the amplifier (natp.cfg). Channel 1 is the Bluetooth uplink, to the phone's Bluetooth link: in natp's own buffers it stays as natp wrote it; in the feeder's buffers (natp writes nothing) it is silence. both channels carried the call's sound. A target with one channel (NBT_A2I_SHIM_TARGET) gets it in that channel.


### `struct`

The CarPlay call's sound into the Bluetooth downlink channel of natp's capture (natp.cfg: device channel 4, Rec_1), as the Bluetooth call's would be there: natp's echo canceller takes the far end from it. Only into a buffer that can be written (checked once per open: a pipe's byte read back into it fails with EFAULT, not a fault, if not).


### `feed`

One step of the feeder for o (called with g_m held, returns with it held): while the CarPlay call's sound is fresh and natp has not touched the handle for 500 ms, buffers of that sound go to the input with natp's handle, as nbt_a2i_beep does it (GetBuffer, fill, Out_Write; Start after the second for this cookie). Returns 1 if it wrote.


## main.c


### Overview

nbt_carplay: wired CarPlay on the NBT, one iPhone session (started by native_service when an iPhone is plugged in; docs/CARPLAY.md).

```
  USB (usb/usb.c)        the iPhone's CarPlay configuration: multiplexor + NCM
network (net/ncm.c)    NCM <-> lwIP, IPv6 link-local (step a)
  lockdown, iAP2        pairing ("Trust", once), carkit service, identification, authentication with the car's
                        chip, CarPlayStartSession (link/lockdown/lockdown.c, link/iap2/iap2.c)
  AirPlay (step b)      the iPhone connects to port 7000: pairing, auth-setup, streams (airplay/airplay.c)
  screen (step c)       H.264 into nbt_decoder's FIFO (screen/screen.c)
  audio, microphone     the car's audio manager (audio/audio.c, audio/mic.c)
keys                  nbt_knob's key lines -> knob / media HID, Siri (input/input.c)

Wireless (--wireless, docs/WIRELESS-BRIDGE.md): the bridge board (USB gadget 1d6b:0104) instead of the iPhone.
Its NCM function carries our lwIP link, bridged on the board to its Wi-Fi access point; the board's relay connects
to our port 7100, tells us its Bluetooth and Wi-Fi (text lines), gets what it publishes over mDNS for us, then
relays the iPhone's iAP2 RFCOMM bytes ("iap2 <address>" line, then raw). iAP2 runs over that (link/iap2/iap2.c, Bluetooth
link), the iPhone joins the Wi-Fi and comes to the AirPlay receiver, and moves iAP2 into the AirPlay tunnel. One
phone session per run: it ends when the AirPlay session ends, when the relay ends before the iPhone came, or when
the screen stream is silent for 10 s (the iPhone went out of range: its connections just go quiet); native_service
starts the next run and the board reconnects when the iPhone is back.

usage: nbt_carplay [--wireless] [--stop-after usb|iap2|net|airplay|video [--seconds N]] [--pcap FILE] [--dump FILE]
                   [--audio-dump DIR] [--no-audio] [--no-mic] [--fps N] [--knob-invert] [--state DIR]
                   [--fifo PATH|none] [--input PATH]
  --stop-after   end N seconds (default 15) after that step worked: usb = configuration and pipes, iap2 =
                 CarPlayStartSession sent, net = the iPhone connected to us over NCM, airplay = pairing and the
                 screen stream set up, video = 60 frames written
Environment (native_service): NBT_AA_MEDIA_OUT (default input_multich_0, f3's input; input_stereo_1 for f6 until
), NBT_AA_PROMPT_OUT (prompts while another source plays, e.g. input_stereo_3), NBT_AUX_SOURCE (our main
source, default f3), NBT_KNOB_INVERT=1,
NBT_AA_BG_FOCUS=1 (no frames to nbt_decoder while the page is not on screen, screen/screen.c), NBT_DRIVE_SIDE=right
(right-hand drive: the dock on the right, /info rightHandDrive; native_service decides it).
Exit status, as always: 0 after a session, 2 wrong arguments, 1 anything else. Why it could not start or ended, and
how far it came, is the log's last line: "summary: result=<CODE> phase=<PHASE> ran_ms=..." (CP_R_* and PH_* in
carplay.h); native_service reads it.
```


### `wireless`

the relay's connection, its lines (bt, bssid, ssid, psk, channel, security, end), ours (what the board publishes over mDNS: deviceid, features, pk, pi, srcvers, model, name, address, port, end), its "iap2" line, then iAP2 over Bluetooth; afterwards (the iPhone moved to Wi-Fi) until the AirPlay session is over. 0 = an AirPlay session was.


## tools/car/carplay_probe/carplay_probe.c


### Overview

```
  nbt_carplay_probe acp           the car's Apple authentication chip: version, certificate, one test signature
  nbt_carplay_probe usb           wait for an iPhone, print what it offers over USB (changes nothing)
  nbt_carplay_probe usb carplay   the same, then ask the iPhone for its CarPlay USB configuration and print what
                                  it offers after that (the iPhone re-connects; unplug it to undo)
  nbt_carplay_probe lockdown      CarPlay configuration, the USB multiplexor in it, a connection to the iPhone's
                                  lockdown service and a few questions that need no pairing (no "Trust" prompt)
  nbt_carplay_probe carkit        pairing (the iPhone asks "Trust"; record in /fs/ram3/carplay-pair), a TLS
                                  session, the service com.apple.carkit.service, iAP2 over it: identification
                                  as a CarPlay car and authentication with the car's chip (the question whether
                                  the iPhone takes the 2.0B chip for CarPlay)

The chip: I2C bus 0, dev-i2c node /dev/i2c/i2c_0/acp (/opt/sys/etc/i2c-conf_x86.cfg). A plain read from a fresh
open returns the registers from 0. How this driver addresses other registers is not known, so
"acp" first tries two ways on register 4 (device id, 00 00 02 00) and keeps the one that works: (1) write the
register number, wait, read (raw I2C, as LIVI / xcertplay; write and an immediate read gave
Input/output error 20 times); (2) the file offset as the register number (pread / pwrite). The chip sleeps between
transfers and may not answer the first one: transfers are retried. Run "acp" without an iPhone plugged in,
so the stock iPod stack does not use the chip at the same time. The certificate goes to /fs/ram3/acp-cert.der.

USB, as in LIVI / xcertplay (GPL-3.0, github.com/shilapi/xcertplay): a vendor request 0x52 (IN, value 0, index 4,
1 byte) makes the iPhone re-connect with an extra configuration that has the Apple USB multiplexor (ff/fe/02) and
a CDC NCM network function (02/0d): the configuration wired CarPlay runs over when the car's USB port can only be
the host (as the NBT's). Here it is only asked for and printed; nothing is selected or opened on it.
```


### `enum`

lockdown over the USB multiplexor (usbmux version 2, as LIVI / xcertplay) after the vendor request a recent iPhone offers 6 configurations; 5 and 6 have the multiplexor (ff/fe/02, bulk 04 out / 85 in) and NCM; 6 also Apple USB Ethernet. Frames: big-endian {protocol, length (whole frame), magic 0xfeedface, our sequence (16 bit), the last sequence received (16 bit)}, then the payload. Start: {0, 20, 2, 0, 0} raw (version 2), the iPhone answers the same; then a "setup" frame (protocol 2, one byte 7). Protocol 6 carries a small TCP: a 20-byte header {source port, destination port, seq, ack, 0x50, flags, window 512, 0, 0}; lockdown listens on 62078. Lockdown messages: a 4-byte big-endian length, then an XML plist.


### `PAIR_DIR`

the pair record (RAM, /fs/ram3/carplay-pair: the iPhone asks "Trust" again after each boot of the car) As libimobiledevice / xcertplay make it: a root key and certificate (CA), a host key and certificate and a certificate for the iPhone's own key (DevicePublicKey), all RSA-2048, empty names, serial 0, SHA-256, signed by the root; HostID and SystemBUID are UUIDs. TLS with lockdown uses the root certificate and key.


### `enum`

iAP2 over the carkit service (as LIVI / xcertplay, wired) Link layer: we send the marker FF 55 02 00 EE 10 and at once a SYN; packets are FF 5A, length (16 bit, all of it), control (80 SYN, 40 ACK, 20 EAK, 10 RST), sequence, acknowledgement, session, header checksum, then the payload and its checksum (checksums: the bytes sum to 0). Our SYN (version 1): 4 packets outstanding, 65535 bytes, no retransmission or acknowledgement timers ("zero acknowledgements", as LIVI wired), sessions 10 control (version 2), 11 external accessory, 12 file transfer; our first sequence 99. The control session carries messages: 40 40, length, id, then parameters (length, id, data; groups nest). Over carkit the iPhone asks for identification (1D00) and authentication (AA00 certificate, AA02 challenge) and answers 1D02 / 1D03 and AA05 / AA04.


### `send_identification`

IdentificationInformation (1D01) as LIVI / xcertplay wired: identity strings, the messages we send and take, power "advanced", 20 mA from the iPhone, an external accessory protocol, English, the USB host transport with the CarPlay interface (NCM control, interface 3 of configuration 6) and a media playback HID remote


### Near `if (used.config != cfg)`

the multiplexor's pipes must be opened through its own interface's attachment. After the configuration is selected the USB stack reports its interfaces (on the next connection at the latest: the iPhone stays in it until unplugged).


## airplay/test_airplay_host.c


### Overview

nbt_carplay host test: the AirPlay receiver (pairing, auth-setup, SETUP, screen, audio, event connection, timing) on the host's loopback, driven by tools/test/carplay_test.py. A fake authentication chip signs with a test RSA key.

test_airplay_host STATE_DIR FIFO_OR_FILE INPUT_FIFO AUDIO_DIR [wireless] wireless (tools/test/carplay_wireless_test.py): the iAP2 tunnel (stream 130) is offered; iAP2's Bluetooth link runs over the first connection to 127.0.0.1:7100 (as the bridge board's relay), with test Wi-Fi parameters.


## screen/test_annexb_host.c


### Overview

Host test for screen/annexb.h: the conversion gives what it gave before for every well-formed frame, and stays inside both buffers for the two malformed ones it used to run past.

gcc -Wall -Wextra -I. plugins/carplay/screen/test_annexb_host.c -o test_annexb_host && ./test_annexb_host


## audio/test_audio_rate_host.c


### Overview

nbt_carplay host test: the mix rate of audio/audio.c (g_rate) and what it does to the sound on the way to the output.

```
  gcc -std=gnu99 -O1 -Wall -Wextra -I. -Iplugins/carplay plugins/carplay/audio/test_audio_rate_host.c -lpthread -lrt -ldl -lm -o test_rate
  ./test_rate        (exit 0 = every check passed)

With the mix at the main output's 44.1 kHz: resample() hands a 44.1 kHz stream's frames on unchanged, the output
step hands the mix on unchanged, and a tone through the whole way (stream -> queue -> mix -> gain at 0 dB -> output)
keeps its level with nothing else added. The same tone with the mix at 48 kHz, as it was, is printed next to it.
The call ring gets the same samples at either mix rate, and the prompt output still gets 48 kHz.
```


## airplay/bplist/test_bplist_host.c


### Overview

```
  gcc -std=gnu99 -Wall -Wextra -I. -Iplugins/carplay plugins/carplay/airplay/bplist/test_bplist_host.c plugins/carplay/airplay/bplist/{bplist,encode,decode,print}.c -o test_bplist
  ./test_bplist        (exit 0 = every check passed)

Strings outside ASCII round trip as UTF-16BE, also 4-byte UTF-8 (an emoji in an iPhone's name: a surrogate pair);
a hand-made UTF-16 surrogate pair decodes to 4-byte UTF-8; a count larger than the data and a plist whose shared
references expand without end are refused instead of read.
```


### `round_trip`

name -> plist -> decoded name


### Near ``

UTF-16BE "a" + U+1F697 (d83d de97) -> "a" + f0 9f 9a 97


## calls/callplan/test_callplan_host.c


### Overview

```
  gcc -std=gnu99 -Wall -Wextra -I. -Iplugins/carplay plugins/carplay/calls/callplan/test_callplan_host.c plugins/carplay/calls/callplan/callplan.c -o test_callplan
  ./test_callplan        (exit 0 = every check passed)

The iPhone's sequences: incoming answered and
not, outgoing, the end in either order, a second call, the timeouts, a foreign connection, failed paths.
```


## input/test_input_host.c


### Overview

```
  gcc -std=gnu99 -Wall -Wextra -I. -Iplugins/carplay plugins/carplay/input/test_input_host.c -lpthread -o test_input
  ./test_input        (exit 0 = every check passed)

Checks what a tilt sends (the end of the axis in its direction, the rest report TILT_MS later, nothing on the
release), and that turns, the push and BACK send what they did.
```


## net/test_ncm_host.c


### Overview

nbt_carplay host test: the NCM link (NTB16) and lwIP. Two processes, each with its own lwIP, joined by two pipes that carries NTB16 blocks in random pieces (as USB transfers may cut them): the "car" (as nbt_carplay) and the "phone", which finds the car by its link-local address (neighbour discovery), sends 2 MB over TCP and gets them back, and a UDP datagram.


### Near `if (pipe(ab) || pipe(ba))`

car -> phone, phone -> car


## util/test_util_host.c


### Overview

nbt_carplay host test: the log's repeat limit, the result and phase names, the summary line and the "stuck" line (util/util.c).

```
  gcc -std=gnu99 -Wall -Wextra -I. -Iplugins/carplay -I<work>/mbedtls-3.6.7/include \
      plugins/carplay/util/test_util_host.c -o test_util -lpthread
  ./test_util [FILE]      (exit 0 = every check passed; FILE: where the log lines under test are kept meanwhile,
                           default test_util_host.tmp in the current folder)
<work>: a work folder of tools/build/build_all.py or tools/build/build_carplay_open.py (only Mbed TLS's headers used:
util/util.c includes them; the generator itself is replaced below). Also with -DSAY_BURST=1 (one line a second per
call site from the start) and with a small -DSAY_SITES=8.

Checks: a call site's first line is printed; its lines beyond the burst within a second are counted, and its next
printed line carries " (+N more)"; call sites do not affect each other; a full table limits nothing more and loses
nothing; say_always is never limited; four threads on one call site lose and mix nothing; every result has a name
of its own and a number below 64; the summary line is ASCII, under 300 characters, and leaves out what was not
reached; it is the log's last line; the stuck line comes after 30 s in one phase, then once a minute, and never
after the first frame.
```
