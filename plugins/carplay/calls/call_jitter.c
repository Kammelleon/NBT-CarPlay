/* SPDX-License-Identifier: GPL-3.0-only
 * nbt_carplay: the jitter buffer of the call audio from the iPhone */

/* Copyright (C) 2026 Valentin Radu */
#include "plugins/carplay/calls/telephony.h"

struct call_audio_state calls_call;   /* its mutex is made by tel_start, before anything uses it */

static void jb_put(int v)   /* g_call.m held */
{
    if (calls_call.n == calls_call.cap) {
        calls_call.rd = (calls_call.rd + 1) % calls_call.cap;
        --calls_call.n;
        ++calls_call.dropped;
    }
    calls_call.jb[(calls_call.rd + calls_call.n) % calls_call.cap] = (short)v;
    ++calls_call.n;
}

void tel_call_pcm(const short* pcm, unsigned frames, unsigned channels, unsigned rate)
{
    unsigned f;
    if (!calls_on || !channels || rate < 8000 || !calls_call.jb)
        return;
    pthread_mutex_lock(&calls_call.m);
    for (f = 0; f < frames; ++f) {
        const short* s = pcm + f * channels;
        const int cur = channels > 1 ? (s[0] + s[1]) / 2 : s[0];
        if (rate >= 2 * calls_nad_rate) {
            calls_call.acc += cur;
            ++calls_call.accn;
            calls_call.pos += calls_nad_rate;
            if (calls_call.pos >= rate) {
                calls_call.pos -= rate;
                jb_put((int)(calls_call.acc / (long)calls_call.accn));
                calls_call.acc = 0;
                calls_call.accn = 0;
            }
            continue;
        }
        while (calls_call.pos < calls_nad_rate) {
            jb_put(calls_call.prev + (int)((long long)(cur - calls_call.prev) * calls_call.pos / calls_nad_rate));
            calls_call.pos += rate;
        }
        calls_call.pos -= calls_nad_rate;
        calls_call.prev = cur;
    }
    pthread_mutex_unlock(&calls_call.m);
}

/* one frame of the far end out of the jitter buffer */
void calls_jb_take(short* o, unsigned k)
{
    unsigned i = 0;
    pthread_mutex_lock(&calls_call.m);
    if (!calls_call.playing && calls_call.n >= calls_call.start)
        calls_call.playing = 1;
    if (calls_call.playing && calls_call.n > calls_call.trim) {   /* the clocks drifted apart: back to the start level */
        const unsigned drop = calls_call.n - calls_call.start;
        calls_call.rd = (calls_call.rd + drop) % calls_call.cap;
        calls_call.n -= drop;
        ++calls_call.trims;
    }
    if (calls_call.playing)
        for (; i < k && calls_call.n; ++i) {
            o[i] = calls_call.jb[calls_call.rd];
            calls_call.rd = (calls_call.rd + 1) % calls_call.cap;
            --calls_call.n;
        }
    if (calls_call.playing && i < k) {   /* a gap: silence, then fill up again */
        calls_call.playing = 0;
        ++calls_call.gaps;
    }
    pthread_mutex_unlock(&calls_call.m);
    for (; i < k; ++i)
        o[i] = 0;
}
