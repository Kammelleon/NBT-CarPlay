/* SPDX-License-Identifier: GPL-3.0-only
 * nbt_carplay: mixes the queues into the output buffers */

/* Copyright (C) 2026 Valentin Radu */
#include "plugins/carplay/audio/engine.h"

void mix_main(short* o, unsigned frames)
{
    unsigned i;
    const int gain = g_gain_q12;
    pthread_mutex_lock(&g_m);
    for (i = 0; i < frames; ++i) {
        int ml = 0, mr = 0, pl = 0, pr = 0, l, r;
        const int m = q_take(&g_q[Q_MEDIA], &ml, &mr);
        const int p = !g_elsewhere && q_take(&g_q[Q_PROMPT], &pl, &pr);
        if (p && g_duck > 0.25)
            g_duck -= 1.0 / 2400;
        else if (!p && g_duck < 1.0)
            g_duck += 1.0 / 24000;
        if (m && !g_calls) {
            if (g_media_cut) {
                g_media_cut = 0;
                g_m_fade = 0.0;
                g_m_tail_l = g_m_last_l;
                g_m_tail_r = g_m_last_r;
            }
            if (g_m_fade < 1.0) {
                g_m_fade += 1.0 / 192.0;   /* 4 ms click-free fade-in / crossfade */
                if (g_m_fade > 1.0)
                    g_m_fade = 1.0;
            }
            g_m_last_l = (double)ml * g_m_fade + g_m_tail_l * (1.0 - g_m_fade);
            g_m_last_r = (double)mr * g_m_fade + g_m_tail_r * (1.0 - g_m_fade);
        } else {
            g_m_fade = 0.0;
            g_m_last_l *= 0.985;   /* smooth ~1.4 ms decay on underrun / skip instead of a step click */
            g_m_last_r *= 0.985;
            if (fabs(g_m_last_l) < 1.0)
                g_m_last_l = 0.0;
            if (fabs(g_m_last_r) < 1.0)
                g_m_last_r = 0.0;
            g_m_tail_l = g_m_last_l;
            g_m_tail_r = g_m_last_r;
        }
        l = (int)(g_m_last_l * g_duck) + pl;
        r = (int)(g_m_last_r * g_duck) + pr;
        lim_process(&g_main_lim, &l, &r, gain);
        clamp(&l);
        clamp(&r);
        o[2 * i] = (short)l;
        o[2 * i + 1] = (short)r;
    }
    pthread_mutex_unlock(&g_m);
}

void mix_prompt(short* o, unsigned frames)
{
    unsigned i;
    const int gain = g_gain_q12;
    pthread_mutex_lock(&g_m);
    for (i = 0; i < frames; ++i) {
        int l = 0, r = 0;
        if (g_elsewhere && g_ready)
            q_take(&g_q[Q_PROMPT], &l, &r);
        lim_process(&g_prompt_lim, &l, &r, gain);
        clamp(&l);
        clamp(&r);
        o[2 * i] = (short)l;
        o[2 * i + 1] = (short)r;
    }
    pthread_mutex_unlock(&g_m);
}

/* one buffer: wait until the input wants it, fill, hand it over; 0 = nothing done. The first buffers are filled at once
 * (2; with more than 3 in flight, all but one: f3's 11), then one per package time. */
int pump(struct out* o, void (*fill)(short*, unsigned))
{
    void* b = 0;
    size_t size = 0;
    int r;
    if (o->primed >= (o->buffers > 3 ? o->buffers - 1 : 2)) {
        const long long due = o->last_write + o->package_ms - 2, now = ms_now();
        if (due - now > 1) {
            sleep_ms((unsigned)(due - now));
            return 0;
        }
        if (g_a2i.notification(o->h) != 0) {
            sleep_ms(1);
            return 0;
        }
    }
    r = g_a2i.buffer(o->h, &b, &size);
    if (r || !b || !size) {
        sleep_ms(2);
        return 0;
    }
    fill((short*)b, (unsigned)(size / o->frame_bytes));
    r = g_a2i.write(o->h, b, size, 0);
    if (r) {
        say("audio: %s output: write failed (%d)", o->name, r);
        sleep_ms(20);
        return 0;
    }
    ++o->primed;
    o->last_write = ms_now();
    return 1;
}

void raise_priority(void)
{
    raise_priority_to(21);   /* above the normal applications, as aa_media_out */
}

struct rate_step g_rs, g_prompt_rs;

static void rs_next(struct rate_step* rs, void (*mix)(short*, unsigned), int* l, int* r)
{
    if (rs->i >= rs->n) {
        mix(rs->blk, 64);
        rs->n = 64;
        rs->i = 0;
    }
    *l = rs->blk[2 * rs->i];
    *r = rs->blk[2 * rs->i + 1];
    ++rs->i;
}

static void rs_fill(struct rate_step* rs, void (*mix)(short*, unsigned), unsigned out_rate, unsigned channels, short* o,
                    unsigned frames)
{
    const double step = (double)RATE / out_rate;
    unsigned k, ch;
    if (!rs->started) {
        rs_next(rs, mix, &rs->pl, &rs->pr);
        rs_next(rs, mix, &rs->cl, &rs->cr);
        rs->pos = 0;
        rs->started = 1;
    }
    for (k = 0; k < frames; ++k) {
        short* f = o + channels * k;
        while (rs->pos >= 1.0) {
            rs->pl = rs->cl;
            rs->pr = rs->cr;
            rs_next(rs, mix, &rs->cl, &rs->cr);
            rs->pos -= 1.0;
        }
        f[0] = (short)(rs->pl + (int)((rs->cl - rs->pl) * rs->pos));
        f[1] = (short)(rs->pr + (int)((rs->cr - rs->pr) * rs->pos));
        for (ch = 2; ch < channels; ++ch)
            f[ch] = 0;
        rs->pos += step;
    }
}

void fill_multi(short* o, unsigned frames)
{
    rs_fill(&g_rs, mix_main, MULTI_RATE, MULTI_CHANNELS, o, frames);
}

void fill_prompt(short* o, unsigned frames)   /* only with the mix at another rate than STEREO_RATE */
{
    rs_fill(&g_prompt_rs, mix_prompt, STEREO_RATE, 2, o, frames);
}
