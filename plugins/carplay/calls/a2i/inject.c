/* SPDX-License-Identifier: GPL-3.0-only
 * libnbt_a2i_shim.so: reads the call ring and injects its sound into natp's buffers */

/* Copyright (C) 2026 Valentin Radu */
#include "plugins/carplay/calls/a2i/shim.h"

pthread_cond_t g_c = PTHREAD_COND_INITIALIZER;

int g_feeder;

struct out g_out[8];

pthread_mutex_t g_m = PTHREAD_MUTEX_INITIALIZER;

static struct callshm* g_cs;

static long long g_cs_try;

struct callshm* callshm(void)
{
    if (!g_cs && now_ms() - g_cs_try >= 1000) {
        int fd;
        g_cs_try = now_ms();
        fd = shm_open(CALLSHM_NAME, O_RDONLY, 0);
        if (fd >= 0) {
            void* m = mmap(0, sizeof(struct callshm), PROT_READ, MAP_SHARED, fd, 0);
            close(fd);
            if (m != MAP_FAILED) {
                g_cs = (struct callshm*)m;
                lg("CarPlay call memory %s mapped", CALLSHM_NAME);
            }
        }
    }
    return g_cs && g_cs->magic == CALLSHM_MAGIC && g_cs->frames == CALLSHM_FRAMES ? g_cs : 0;
}

/* with g_m held: a CarPlay telephony stream is open and its sound came within 300 ms (per reader: its last look) */
int fresh_at(uint32_t* last_w, long long* changed_ms, long long now)
{
    struct callshm* cs = callshm();
    uint32_t w;
    if (!cs)
        return 0;
    w = cs->wpos;
    if (w != *last_w) {
        *last_w = w;
        *changed_ms = now;
    }
    return cs->active && now - *changed_ms <= 300;
}

int fresh(struct out* o, long long now)
{
    return fresh_at(&o->last_w, &o->changed_ms, now);
}

/* the next sample of the call's ring at another rate: between two samples, linear; LEAD_FRAMES behind the newest,
 * caught up when further than MAX_LAG */
short ring_next(const struct callshm* cs, uint32_t w, uint32_t* rpos, unsigned* acc, unsigned rate,
                       unsigned long long* underruns, unsigned long long* resyncs)
{
    int lag = (int)(w - *rpos);
    short v = 0;
    if (lag > MAX_LAG || lag < 0) {
        *rpos = w - LEAD_FRAMES;
        lag = LEAD_FRAMES;
        ++*resyncs;
    }
    if (lag > 1) {
        const int a0 = cs->ring[*rpos & (CALLSHM_FRAMES - 1)];
        const int a1 = cs->ring[(*rpos + 1) & (CALLSHM_FRAMES - 1)];
        v = (short)(a0 + (int)((long long)(a1 - a0) * *acc / rate));
    } else if (lag > 0)
        v = cs->ring[*rpos & (CALLSHM_FRAMES - 1)];
    else
        ++*underruns;
    *acc += CALLSHM_RATE;
    while (*acc >= rate) {
        *acc -= rate;
        if ((int)(w - *rpos) > 0)
            ++*rpos;
    }
    return v;
}

/* MIC_RAW_FLAG (calls/callshm/callshm.h), looked at once a second */
int mic_raw(long long now)
{
    static long long next;
    static int raw;
    if (now >= next) {
        next = now + 1000;
        raw = access(MIC_RAW_FLAG, F_OK) == 0;
    }
    return raw;
}

/* natp: the buffer is natp's (written by it), not the feeder's */
void inject(struct out* o, void* buf, size_t size, int natp)
{
    struct callshm* cs = callshm();
    const long long now = now_ms();
    short* s = (short*)buf;
    unsigned frames, i, c;
    uint32_t w;
    ++o->writes;
    if (now >= o->next_log) {
        o->next_log = now + 10000;
        lg("%s: %llu buffers handed over (%llu GetBuffer, %llu GetNotification, %llu Start, %llu Stop), %llu frames "
           "injected, %llu underruns, %llu catch-ups", g_target, o->writes, o->buffers, o->notifications, o->starts,
           o->stops, o->injected, o->underruns, o->resyncs);
    }
    if (!cs || o->bps != 2 || !o->channels || !o->rate)
        return;
    w = cs->wpos;
    if (w != o->last_w) {
        o->last_w = w;
        o->changed_ms = now;
    }
    if (!fresh(o, now)) {
        if (o->injecting) {
            o->injecting = 0;
            lg("%s: CarPlay call sound off (%llu frames injected)", g_target, o->injected);
        }
        return;
    }
    if (!o->injecting) {
        o->injecting = 1;
        o->rpos = w - LEAD_FRAMES;
        o->acc = 0;
        lg("%s: CarPlay call sound on (%u Hz, %u channel(s), %u bytes per write)", g_target, o->rate, o->channels,
           (unsigned)size);
    }
    frames = (unsigned)(size / (2u * o->channels));
    if (natp && o->channels >= 2 && !mic_raw(now))   /* natp's uplink (channel 1), copied before anything is written */
        up_copy(s, frames, o->channels, o->rate, now);
    for (i = 0; i < frames; ++i) {
        const short v = ring_next(cs, w, &o->rpos, &o->acc, o->rate, &o->underruns, &o->resyncs);
        if (o->channels < 2) {
            s[i] = v;
            continue;
        }
        if (!natp)
            for (c = 0; c < o->channels; ++c)
                s[i * o->channels + c] = 0;
        s[i * o->channels + 1] = v;
    }
    o->injected += frames;
}
