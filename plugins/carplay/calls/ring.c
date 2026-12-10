/* SPDX-License-Identifier: GPL-3.0-only
 * nbt_carplay: the ringtone of a call from the iPhone */

/* Copyright (C) 2026 Valentin Radu */
#include "plugins/carplay/calls/telephony.h"

#define RING_PREBUF (RING_RATE * 60u / 1000u)   /* 60 ms reserve before starting playback */

#define RING_MAX_Q RING_RATE               /* 1 s hysteresis cap (absorbs 093 setup latency without stale lag) */

#define RING_CUT_TO (RING_RATE / 4u)       /* trim back to 250 ms in one smooth crossfaded step */

struct ring_state calls_ring = {PTHREAD_MUTEX_INITIALIZER, 0, 0, 0, 1, 0, 0, 0, 0.0, 0.0, 0.0, 0, 0, 0, 0, 0, 0, 0, 0};

/* the ringtone (S16 interleaved, `channels`, `rate`) into the ring queue at 44100 mono */
void tel_ring_pcm(const short* pcm, unsigned frames, unsigned channels, unsigned rate)
{
    unsigned f;
    if (!calls_on || !channels || rate < 8000 || !calls_ring.q)
        return;
    pthread_mutex_lock(&calls_ring.m);
    for (f = 0; f < frames; ++f) {
        const short* s = pcm + f * channels;
        const int cur = channels > 1 ? (s[0] + s[1]) / 2 : s[0];
        while (calls_ring.pos < RING_RATE) {
            const int v = calls_ring.prev + (int)((long long)(cur - calls_ring.prev) * calls_ring.pos / RING_RATE);
            if (calls_ring.n == RING_Q) {   /* full: the oldest goes */
                calls_ring.rd = (calls_ring.rd + 1) % RING_Q;
                --calls_ring.n;
            }
            calls_ring.q[(calls_ring.rd + calls_ring.n) % RING_Q] = (short)v;
            ++calls_ring.n;
            calls_ring.pos += rate;
        }
        calls_ring.pos -= RING_RATE;
        calls_ring.prev = cur;
    }
    if (calls_ring.n > RING_MAX_Q) {
        const unsigned drop = calls_ring.n - RING_CUT_TO;
        calls_ring.rd = (calls_ring.rd + drop) % RING_Q;
        calls_ring.n -= drop;
        calls_ring.cut = 1;
    }
    pthread_mutex_unlock(&calls_ring.m);
}

/* 1: not the time for the next buffer yet (slept) */
static int ring_wait_turn(long long last, long long package_ms)
{
    const long long due = last + package_ms - 2, now = ms_now();
    if (due - now > 1) {
        sleep_ms((unsigned)(due - now));
        return 1;
    }
    if (calls_a2i.notification(calls_ring.h) != 0) {
        sleep_ms(1);
        return 1;
    }
    return 0;
}

/* channel 1 silent, channel 2 the queued ringtone with its fades; under calls_ring.m */
static void ring_fill(short* o, unsigned frames)
{
    unsigned i;
    for (i = 0; i < frames; ++i) {
        int calls_have = 0, s = 0;
        o[2 * i] = 0;
        if (calls_ring.waiting) {
            if (calls_ring.n >= RING_PREBUF)
                calls_ring.waiting = 0;
        }
        if (!calls_ring.waiting) {
            if (calls_ring.n) {
                s = calls_ring.q[calls_ring.rd];
                calls_ring.rd = (calls_ring.rd + 1) % RING_Q;
                --calls_ring.n;
                calls_have = 1;
            } else {
                calls_ring.waiting = 1;
                ++calls_ring.dry;
            }
        }
        if (calls_have) {
            if (calls_ring.cut) {
                calls_ring.cut = 0;
                calls_ring.fade = 0.0;
                calls_ring.tail = calls_ring.last;
            }
            if (calls_ring.fade < 1.0) {
                calls_ring.fade += 1.0 / 176.0;   /* ~4 ms fade-in / crossfade at 44.1 kHz */
                if (calls_ring.fade > 1.0)
                    calls_ring.fade = 1.0;
            }
            calls_ring.last = (double)s * calls_ring.fade + calls_ring.tail * (1.0 - calls_ring.fade);
        } else {
            calls_ring.fade = 0.0;
            calls_ring.last *= 0.985;
            if (fabs(calls_ring.last) < 1.0)
                calls_ring.last = 0.0;
            calls_ring.tail = calls_ring.last;
        }
        o[2 * i + 1] = (short)(calls_ring.last >= 0.0 ? calls_ring.last + 0.5 : calls_ring.last - 0.5);
    }
}

/* the ring stream: like audio/audio.c's outputs (3 x 4096 bytes, the legacy cookie: it starts on the second write);
 * channel 1 silent, channel 2 the ringtone (silence while none is queued) */
static void* ring_thread(void* arg)
{
    const long long package_ms = 4096 / 4 * 1000 / RING_RATE;
    long long last = 0;
    unsigned primed = 0, fails = 0;
    struct sched_param sp;
    int policy;
    (void)arg;
    if (pthread_getschedparam(pthread_self(), &policy, &sp) == 0) {
        sp.sched_priority = 21;   /* match audio/audio.c A2I writer priority */
        pthread_setschedparam(pthread_self(), SCHED_RR, &sp);
    }
    while (!calls_ring.stop) {
        void* b = 0;
        size_t size = 0;
        unsigned frames;
        int r;
        if (primed >= 2 && ring_wait_turn(last, package_ms))
            continue;
        r = calls_a2i.buffer(calls_ring.h, &b, &size);
        if (r || !b || !size) {
            sleep_ms(2);
            continue;
        }
        frames = (unsigned)(size / 4);
        pthread_mutex_lock(&calls_ring.m);
        ring_fill((short*)b, frames);
        calls_ring.frames += frames;
        pthread_mutex_unlock(&calls_ring.m);
        if (calls_a2i.write(calls_ring.h, b, size, 0)) {
            ++calls_ring.fails;
            if (++fails >= 50) {
                say("tel: ring: 50 writes failed in a row: the ring stream is dead");
                calls_ring.dead = 1;
                break;
            }
            sleep_ms(20);
            continue;
        }
        fails = 0;
        ++primed;
        last = ms_now();
    }
    return 0;
}

static void ring_close(void)
{
    if (calls_ring.t_on) {
        calls_ring.stop = 1;
        pthread_join(calls_ring.t, 0);
        calls_ring.t_on = 0;
    }
    if (calls_ring.h) {
        calls_a2i.close(&calls_ring.h);
        calls_ring.h = 0;
        say("tel: ring: /input_stereo_4 closed (%llu frames, %llu without ringtone, %llu failed writes)",
            calls_ring.frames, calls_ring.dry, calls_ring.fails);
    }
}

/* -1 failed, 0 aborted, 1 up */
int calls_ring_up(void)
{
    struct a2i_config c;
    const long long t0 = ms_now();
    int r;
    memset(&c, 0, sizeof(c));
    c.magic = 0x02000000;
    c.direction = 0;
    c.one = 1;
    c.buffers = 3;
    c.buffer_bytes = 4096;
    c.channels = 2;
    c.bytes_per_sample = 2;
    c.rate = RING_RATE;
    c.endpoint = "input_stereo_4";
    c.interleaved = 1;
    c.cookie = 0x05555555;
    c.timeout_ms = 1500;
    pthread_mutex_lock(&calls_ring.m);
    calls_ring.rd = calls_ring.n = calls_ring.pos = 0;
    calls_ring.waiting = 1;
    calls_ring.cut = 0;
    calls_ring.prev = 0;
    calls_ring.fade = calls_ring.last = calls_ring.tail = 0.0;
    calls_ring.frames = calls_ring.dry = calls_ring.fails = 0;
    pthread_mutex_unlock(&calls_ring.m);
    calls_ring.h = 0;
    calls_ring.stop = calls_ring.dead = 0;
    r = calls_a2i.open(&calls_ring.h, &c);
    if (r || !calls_ring.h) {
        say("tel: ring: /input_stereo_4 not opened (%d %s)", r, calls_a2i.error ? calls_a2i.error(r) : "");
        calls_ring.h = 0;
        return -1;
    }
    calls_ring.t_on = !pthread_create(&calls_ring.t, 0, ring_thread, 0);
    if (!calls_ring.t_on) {
        ring_close();
        return -1;
    }
    say("tel: ring: /input_stereo_4 open (first), asking nbt_knob for the focus (0x80, 0x01)");
    r = calls_wait_have("ring", 7000, CPA_RING_DOWN);
    if (r > 0)
        say("tel: ring: up (connection 093) %lld ms after the ringing", ms_now() - t0);
    return r;
}

void calls_ring_down(void)
{
    ring_close();
    if (!strcmp(calls_want_text, "ring"))
        calls_want("");
}
