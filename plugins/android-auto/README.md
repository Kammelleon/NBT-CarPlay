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
