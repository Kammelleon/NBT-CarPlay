/* SPDX-License-Identifier: GPL-3.0-only
 * libnbt_a2i_shim.so: the buffers natp holds and the pending writes */

/* Copyright (C) 2026 Valentin Radu */
#include "plugins/carplay/calls/a2i/shim.h"

struct ref_state g_ref = {0, 0, 0, 0, 0, -1, 0, 0, 0};

int writable(void* p)
{
    int fd[2], ok = 0;
    if (pipe(fd))
        return 0;
    if (write(fd[1], p, 1) == 1 && read(fd[0], p, 1) == 1)
        ok = 1;
    close(fd[0]);
    close(fd[1]);
    return ok;
}

/* with g_m held: a buffer natp's capture returned */
void ref_put(void* buf, size_t size)
{
    struct callshm* cs = callshm();
    const long long now = now_ms();
    short* sm = (short*)buf;
    size_t frames, f;
    uint32_t w;
    if (!cs || g_mic_bps != 2 || g_mic_ch < 4 || !g_mic_rate || mic_raw(now))
        return;
    if (!fresh_at(&g_ref.last_w, &g_ref.changed_ms, now)) {
        if (g_ref.on) {
            g_ref.on = 0;
            lg("downlink into natp's capture: off (%llu frames, %llu underruns, %llu catch-ups)", g_ref.frames,
               g_ref.underruns, g_ref.resyncs);
        }
        return;
    }
    if (g_ref.writable < 0) {
        g_ref.writable = writable(buf);
        lg("downlink into natp's capture: its buffers %s", g_ref.writable ? "can be written" : "are READ-ONLY: not done");
    }
    if (!g_ref.writable)
        return;
    w = cs->wpos;
    if (!g_ref.on) {
        g_ref.on = 1;
        g_ref.rpos = w - LEAD_FRAMES;
        g_ref.acc = 0;
        g_ref.frames = g_ref.underruns = g_ref.resyncs = 0;
        lg("downlink into natp's capture: on (channel 4, %u Hz)", g_mic_rate);
    }
    frames = size / (2u * g_mic_ch);
    for (f = 0; f < frames; ++f)
        sm[f * g_mic_ch + 3] = ring_next(cs, w, &g_ref.rpos, &g_ref.acc, g_mic_rate, &g_ref.underruns, &g_ref.resyncs);
    g_ref.frames += frames;
}

struct out* find(void* h)
{
    int i;
    for (i = 0; i < 8; ++i)
        if (h && g_out[i].h == h)
            return &g_out[i];
    return 0;
}

/* with g_m held: the buffer natp got last, now written by it, gets the CarPlay call's sound */
void flush_pending(struct out* o)
{
    if (o->pending) {
        inject(o, o->pending, o->pending_size, 1);
        o->pending = 0;
    }
}

void note(const char* what, unsigned long long n)
{
    if (n <= 3)
        lg("%s: %s #%llu", g_target, what, n);
}
