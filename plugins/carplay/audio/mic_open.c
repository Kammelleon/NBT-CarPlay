/* SPDX-License-Identifier: GPL-3.0-only
 * nbt_carplay: opens the microphone capture (natp first for a call, Siri's scenario, our own endpoint) */

/* Copyright (C) 2026 Valentin Radu */
#include "plugins/carplay/audio/mic_capture.h"

static void mic_config_fill(struct a2i_config* c, const struct mic_env* e)
{
    memset(c, 0, sizeof(*c));
    c->magic = 0x02000000;
    c->direction = 1;
    c->one = 1;
    c->buffers = 8;
    c->buffer_bytes = 2048;
    c->channels = e->in_ch;
    c->bytes_per_sample = 2;
    c->rate = e->in_rate;
    c->endpoint = e->endpoint;
    c->interleaved = e->in_ch > 1;
    c->cookie = 0x0ABABABA;
    c->timeout_ms = 2000;
}

static void mic_wait_for_natp(void)
{
    const long long t0 = ms_now();
    struct micshm* ms = 0;
    while (!mic_closing && !g_stop && ms_now() - t0 < 1500) {
        if ((ms = mic_shared()) && (uint32_t)ms_now() - ms->stamp_ms < 300)
            break;
        ms = 0;
        sleep_ms(20);
    }
    say("mic: a call: %s after %lld ms", ms ? "natp's capture runs" : "no capture by natp, ours opens",
        ms_now() - t0);
}

static void mic_ask_for_siri(struct mic_state* x, const struct mic_env* e)
{
    const long long t0 = ms_now();
    flag_set(SIRI_MIC_WANT, 0);
    while (!mic_closing && !g_stop && ms_now() - t0 < 800 && access(SIRI_MIC_OK, F_OK))
        sleep_ms(20);
    if (!access(SIRI_MIC_OK, F_OK)) {
        x->prepro = 1;
        x->cur_rate = e->prepro_rate;
        x->cur_ch = 1;
        x->c.endpoint = SIRI_MIC_ENDPOINT;
        x->c.channels = 1;
        x->c.rate = e->prepro_rate;
        x->c.interleaved = 0;
        x->m.gain = e->prepro_gain;
    }
    say("mic: Siri: %s after %lld ms",
        x->prepro ? "natp's noise-reduced microphone" : "none from natp, raw microphones", ms_now() - t0);
}

/* 0: our capture runs; -1: it did not open */
static int mic_open_own(struct mic_state* x, const struct mic_env* e)
{
    int r = x->a.open(&x->h, &x->c);
    if ((r || !x->h) && x->prepro) {
        say("mic: %s: open failed (%d), raw microphones", SIRI_MIC_ENDPOINT, r);
        x->prepro = 0;
        mic_use_raw(x, e);
        x->h = 0;
        r = x->a.open(&x->h, &x->c);
    }
    if (r || !x->h) {
        say("mic: %s: open failed (%d)", x->c.endpoint, r);
        return -1;
    }
    r = x->a.start(x->h);
    if (r) {
        say("mic: start failed (%d)", r);
        x->a.close(&x->h);
        return -1;
    }
    mic_capturing = 1;
    return 0;
}

/* 0: on to the loop (our capture runs, or the call plan holds the microphone); -1: no microphone */
int mic_prepare(struct mic_state* x, const struct mic_env* e)
{
    if (!x->m.pkt || !x->m.wire || e->in_ch < 1 || e->in_rate < 8000 || (mic_codec == CODEC_OPUS && !x->m.enc) ||
        a2i_load(&x->a)) {
        say("mic: no microphone (A2I library or memory)");
        return -1;
    }
    x->m.s = net_udp(0, 0);
    if (x->m.s < 0)
        return -1;
    mic_config_fill(&x->c, e);
    /* A call: natp first. So for a call our capture opens only after up to 1.5 s without natp's capture (a call only
     * over CarPlay: no natp). */
    if (mic_call && !tel_mode())   /* no shim in the CarPlay-only call mode: no natp capture to wait for */
        mic_wait_for_natp();
    if (!mic_call && e->prepro_on && !tel_mic_held())
        mic_ask_for_siri(x, e);
    if (tel_mic_held()) {   /* the call plan holds the microphone: nothing of ours opens (see the header) */
        say("mic: the call plan holds the microphone: natp's uplink from the call path, no capture of ours");
        x->h = 0;
        return 0;
    }
    return mic_open_own(x, e);
}
