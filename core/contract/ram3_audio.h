/* SPDX-License-Identifier: GPL-3.0-only
 * Files in /fs/ram3 that hand the car's sound between knob and the phone sessions. */
#ifndef CORE_CONTRACT_RAM3_AUDIO_H
#define CORE_CONTRACT_RAM3_AUDIO_H

/* The car's main audio source (hex) or none, written by knob. */
#define RAM3_SOURCE "/fs/ram3/nbt-aa-source"
/* The source knob uses for phone audio; missing means knob is not running. */
#define RAM3_AUXSOURCE "/fs/ram3/nbt-aa-auxsource"
/* knob asks the session to open input_multich_0 before it switches. */
#define RAM3_OUT_WANT "/fs/ram3/nbt-aa-out-want"
/* The session's main audio output is open. */
#define RAM3_OUT_OPEN "/fs/ram3/nbt-aa-out-open"
/* The session has a prompt waiting and wants connection b8. */
#define RAM3_PROMPT "/fs/ram3/nbt-aa-prompt"
/* knob built connection b8 for the prompt. */
#define RAM3_PROMPT_READY "/fs/ram3/nbt-aa-prompt-ready"
/* Live audio gain in dB while the gain gauge turns, from the plugin. */
#define RAM3_GAIN "/fs/ram3/nbt-aa-gain"
/* The phone's voice assistant is active. */
#define RAM3_VOICE "/fs/ram3/nbt-aa-voice"
/* The phone's microphone is open; knob mutes the car's source meanwhile. */
#define RAM3_MIC "/fs/ram3/nbt-aa-mic"
/* The phone's playback state: 2 playing, 3 paused. */
#define RAM3_MEDIA "/fs/ram3/nbt-aa-media"
/* The Android Auto phone's track title and artist, for knob. */
#define RAM3_NOWPLAYING "/fs/ram3/nbt-aa-nowplaying"
/* Switch the car's source to the phone and start playback; taken by knob. */
#define RAM3_LISTEN "/fs/ram3/nbt-aa-listen"
/* CarPlay tells knob that Siri's microphone is open. */
#define RAM3_CP_SIRI_MIC_WANT "/fs/ram3/nbt-cp-siri-mic-want"
/* knob tells CarPlay that the Siri microphone scenario runs. */
#define RAM3_CP_SIRI_MIC_OK "/fs/ram3/nbt-cp-siri-mic-ok"
/* Test switch: the raw microphone, nothing mixed into it. */
#define RAM3_CP_MIC_RAW "/fs/ram3/nbt-cp-mic-raw"
/* Test switch: ms of quiet before the iPhone's audio, default 1000. */
#define RAM3_CP_SKIP_MS "/fs/ram3/nbt-cp-skip-ms"
/* Test switch: write the call's audio to a WAV in /fs/ram3. */
#define RAM3_CP_DUMP_CALL "/fs/ram3/nbt-cp-dump-call"
/* Copy of the car's A2I library that the shim loads. */
#define RAM3_A2I_REAL_SO "/fs/ram3/nbt-a2i-real.so"
/* The A2I shim's log. */
#define RAM3_A2I_SHIM_LOG "/fs/ram3/nbt-a2i-shim.log"

#endif
