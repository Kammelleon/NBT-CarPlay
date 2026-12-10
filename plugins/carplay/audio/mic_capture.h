/* SPDX-License-Identifier: GPL-3.0-only
 * nbt_carplay: the microphone thread's state, shared by its setup, loop and natp files */

/* Copyright (C) 2026 Valentin Radu */
#ifndef PLUGINS_CARPLAY_AUDIO_MIC_CAPTURE_H
#define PLUGINS_CARPLAY_AUDIO_MIC_CAPTURE_H

#include "plugins/carplay/audio/capture.h"

/* the NBT_MIC_* settings, read once at the thread's start */
struct mic_env {
    const char* endpoint;
    unsigned in_rate, in_ch;
    int hf_gain, prepro_on, prepro_gain;
    unsigned prepro_rate;
};

struct mic_state {
    struct a2i a;
    struct a2i_config c;
    struct mic m;
    void* h;
    int reopens, shared, up;
    long long last;
    unsigned long long buffers, shared_frames, up_frames;
    uint32_t rpos, upos;
    int prepro, base_gain, tel_up;
    unsigned tel_pos;
    long long tel_fed;
    unsigned long long tel_frames, tel_pads;
    unsigned cur_rate, cur_ch;
    long long next_check;
    short tmp[512 * MICSHM_CHANNELS];
};

struct micshm* mic_shared(void);
void mic_use_raw(struct mic_state* x, const struct mic_env* e);
int mic_prepare(struct mic_state* x, const struct mic_env* e);
void mic_loop(struct mic_state* x, const struct mic_env* e);
void mic_from_call_plan(struct mic_state* x, const struct mic_env* e);
void mic_from_uplink(struct mic_state* x, const struct mic_env* e, struct micshm* ms);
void mic_from_natp_capture(struct mic_state* x, struct micshm* ms);

#endif
