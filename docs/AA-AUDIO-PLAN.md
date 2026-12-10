# Android Auto audio without Bluetooth – status 7.11.2026

## Findings
- **Beep test via A2I** (`nbt_a2i_beep`, source in `tools/car/`, scripts in `experiments/audio/` on the `attic` branch):
  - Writes to `input_stereo_1` through `_5` succeeded, but nothing was audible.
  - `input_stereo_0` hung on open because it is in use (BT/Media).
  - Result: An input is only audible if the corresponding source is active in the audio management.
- **Cinemo `NmeCmdLine`** does not play WAV files (0 samples, also with `-n`).
- **Audio architecture of the NBT:**
  - The amplifier / ConnectionMaster is external: FBlock **03** at address **0x100E**.
  - The HMI builds connections there (`CPxyConnectionMaster::BuildHighSyncConnection`, `RemoveHighSyncConnection`).
  - The replies to the HMI are fkt **053** op=D (ResultAck `00 02`, `00 03`, …) and status fkt **C03** (connection table,
    e.g. `00 00 00 01 00`, `00 00 00 be 00`).
  - The request itself is not visible in the capture because it goes to an external device.
  - Evidence: `build/audio-trace-20261107/atrace.log` (source change via the MODE key: FBlock 15/02 fkt 513) and
    `build/video-trace-20261107/trace.log`.
- **Browser audio as in the reference (NBT Evo):**
  - `/opt/sys/bin/dev-libasound -x input_stereo_3` (Connectivity.cfg) and the driver `/opt/mm/lib/libasound/libasound.so` are
    present, as is the package `CONN_BROWSER_AUDIO`.
  - `audioconn` is missing on this NBT.
  - HMI strings: `CPxyBrowser::CSourceActivity`, `EBrowserAudioSourceType`, `getConnIDForAudioSource`.
- **Telephony** runs through the TCB (`devu-cdc_tcm-io_amp`, `play_dev=/input_mono_3`). **Bluetooth A2DP** (Media → Bluetooth)
  works in principle, but is unreliable with the OnePlus.

## Plan
1. **Offline:**
   - Read the serializer of `CPxyConnectionMaster::CBuildHighSyncConnection` in HmiMain3D: function ID (presumably 053),
     payload (handle, connection ID, sink).
   - Determine the connection ID of the browser source (reference: 0xb8; the table `EAudioConnectionIDs` in HmiMain3D).
2. **AA side:**
   - `NBT_SDR_DROP` without channel 9 (media sink), keep channel 8 (announcements).
   - PCM from `setAudioFrameCallback` into a ring buffer.
3. **Output:**
   - PCM through `libasound.so` (`snd_pcm_open_preferred`, 16 bit stereo, 44.1 kHz according to the reference; resampler 48 → 44.1 kHz from the
     reference) into `input_stereo_3`.
4. **Route:**
   - On the first sound `BuildHighSyncConnection(browser ID)` to 0x100E, `Remove` after silence. This goes through the send function
     of nbt_knob/nbt_hwvideo (`Client::send`).
5. **Test in the car** with the beep test through libasound and a built connection, then with AA music. Every send test only with
   approval.

## Update 2026-11-18 (fork, car-tested, English)

The audio path works on the original NBT (F30), tested with `nbt_key` and `nbt_a2i_beep`:

1. `nbt_key cm 053 6 00 18 00 b8`: ConnectionMaster builds connection `0xb8`.
2. `nbt_a2i_beep input_stereo_3 2`: the beeps are audible (A2I client, 48 kHz 16 bit stereo).
3. `nbt_key cm 054 6 00 19 00 b8`: the connection is removed, the main source plays again.

**ConnectionMaster methods** (FBlock 03 at 100E; HmiMain3D `CPxyConnectionMaster` method table, `0x8b818f1`):

| fkt | Method | Data |
| --- | --- | --- |
| `053` | BuildHighSyncConnection | handle (2 bytes), connection (2 bytes); 5 bytes = error 05 (length) |
| `054` | RemoveHighSyncConnection | handle (2 bytes), connection (2 bytes) |
| `C03` | HighSyncConnectionTable (status) | `00 00`, then per connection: id (2 bytes), state (1 byte) |
| `C05` | HighSyncConnectionControl | not used |

State in `C03`: `00` = playing, `04` = muted by an interrupting connection. Example while `b8` is built over AUX:
`00 00 00 bb 04 00 b8 00`.

**Connection IDs**: HmiMain3D has a table of 136 rows {EAudioSource, three connection IDs, category} at `0x9877344`
(read by `CHmiAudioSink::getConnIDForAudioSource`). Category `01` holds the main sources (`01` radio, `bb` AUX, `c7`
Bluetooth audio, ...), `b8` is category `0b`.

**`b8` (browser, NBT-AAD: `eSRC_BROWSER`, "interrupting entertainment")** is not a main source: while it is built the
amplifier mutes the main source, but iDrive and the source status still report the main source, so the steering wheel
keys still act on it (car 2026-11-18: rocker changed the selected source's tracks / stations). Good for navigation
prompts; for music a real main source (category `01`) with a writable input is needed.

NBT-AAD's browser audio mode (`src/audio/browser_audio.*`, mixer, resampler, libasound shim) is built for exactly this
connection; it builds / removes it through BMW's `audioconn` tool, which this NBT does not have. Here `053` / `054` over
MOST take its place.
