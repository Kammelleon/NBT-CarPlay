/* SPDX-License-Identifier: GPL-3.0-only
 * nbt_carplay: captures the microphone and sends the packets */

/* Copyright (C) 2026 Valentin Radu */
#include "plugins/carplay/audio/mic_capture.h"

static void mic_env_read(struct mic_env* e)
{
    e->endpoint = getenv("NBT_MIC_ENDPOINT") ? getenv("NBT_MIC_ENDPOINT") : "/output_multich_0";
    e->in_rate = getenv("NBT_MIC_RATE") ? (unsigned)atoi(getenv("NBT_MIC_RATE")) : 22050;
    e->in_ch = getenv("NBT_MIC_CHANNELS") ? (unsigned)atoi(getenv("NBT_MIC_CHANNELS")) : 4;
    e->hf_gain = getenv("NBT_MIC_HF_GAIN") ? atoi(getenv("NBT_MIC_HF_GAIN")) : 1;
    e->prepro_on = !getenv("NBT_MIC_PREPRO") || atoi(getenv("NBT_MIC_PREPRO")) != 0;
    e->prepro_gain = getenv("NBT_MIC_PREPRO_GAIN") ? atoi(getenv("NBT_MIC_PREPRO_GAIN")) : 1;
    e->prepro_rate = getenv("NBT_MIC_PREPRO_RATE") ? (unsigned)atoi(getenv("NBT_MIC_PREPRO_RATE")) : 44100;
}

static void mic_state_init(struct mic_state* x, const struct mic_env* e)
{
    x->h = 0;
    x->reopens = x->shared = x->up = 0;
    x->buffers = x->shared_frames = x->up_frames = 0;
    x->rpos = x->upos = 0;
    x->prepro = x->tel_up = 0;
    x->tel_pos = 0;
    x->tel_fed = 0;
    x->tel_frames = x->tel_pads = 0;
    x->cur_rate = e->in_rate;
    x->cur_ch = e->in_ch;
    x->next_check = 0;
}

static void mic_packets_init(struct mic* m)
{
    memset(m, 0, sizeof(*m));
    m->s = -1;
    m->gain = getenv("NBT_MIC_GAIN") ? atoi(getenv("NBT_MIC_GAIN")) : 4;
    m->per_packet = mic_frames > 0 && mic_codec != CODEC_OPUS ? (unsigned)mic_frames : (unsigned)mic_rate / 50;
    m->pkt = (short*)malloc(m->per_packet * 2 * (unsigned)mic_channels);
    m->wire = (unsigned char*)malloc(12 + m->per_packet * 2 * (unsigned)mic_channels + 16 + 8 + 1500);
    m->enc = mic_codec == CODEC_OPUS ? encoder_open(mic_rate, mic_channels) : 0;
}

void mic_use_raw(struct mic_state* x, const struct mic_env* e)
{
    x->cur_rate = e->in_rate;
    x->cur_ch = e->in_ch;
    x->c.endpoint = e->endpoint;
    x->c.channels = e->in_ch;
    x->c.rate = e->in_rate;
    x->c.interleaved = e->in_ch > 1;
    x->m.gain = x->base_gain;
}

static void mic_close(struct mic_state* x)
{
    if (x->h) {
        x->a.stop(x->h);
        x->a.close(&x->h);
    }
    mic_capturing = 0;
    say("mic: closed after %llu packets (%llu buffers, %llu frames from the hands-free capture, %llu from its uplink)",
        x->m.sent, x->buffers, x->shared_frames, x->up_frames);
    if (x->tel_frames || x->tel_pads)
        say("mic: the call path: %llu samples of natp's uplink, %llu times 20 ms of silence", x->tel_frames,
            x->tel_pads);
}

void* mic_thread(void* arg)
{
    struct mic_env e;
    struct mic_state x;
    (void)arg;
    mic_env_read(&e);
    mic_state_init(&x, &e);
    mic_packets_init(&x.m);
    x.base_gain = x.m.gain;
    if (!mic_prepare(&x, &e)) {
        flag_set(MIC_FLAG, 0);
        say("mic: %s %u Hz %u ch -> %s %d Hz %d ch, %u frames per packet, gain %d", x.c.endpoint, x.cur_rate,
            x.cur_ch, codec_name(mic_codec), mic_rate, mic_channels, x.m.per_packet, x.m.gain);
        x.last = ms_now();
        mic_loop(&x, &e);
        mic_close(&x);
    }
    encoder_close(x.m.enc);
    flag_clear(MIC_FLAG);
    flag_clear(SIRI_MIC_WANT);
    net_close(x.m.s);
    free(x.m.pkt);
    free(x.m.wire);
    return 0;
}
