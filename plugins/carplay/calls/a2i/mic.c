/* SPDX-License-Identifier: GPL-3.0-only
 * libnbt_a2i_shim.so: copies natp's microphone buffers to the microphone memory */

/* Copyright (C) 2026 Valentin Radu */
#include "plugins/carplay/calls/a2i/shim.h"

void* g_mic_h;

unsigned g_mic_ch, g_mic_rate, g_mic_bps;

unsigned long long g_mic_buffers;

static struct micshm* g_ms;

static struct micshm* micshm(void)
{
    if (!g_ms) {
        int fd = shm_open(MICSHM_NAME, O_RDWR | O_CREAT, 0666);
        if (fd >= 0) {
            if (ftruncate(fd, sizeof(struct micshm)) == 0) {
                void* m = mmap(0, sizeof(struct micshm), PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
                if (m != MAP_FAILED) {
                    g_ms = (struct micshm*)m;
                    g_ms->version = 2;
                    g_ms->magic = MICSHM_MAGIC;
                    lg("microphone memory %s mapped", MICSHM_NAME);
                }
            }
            close(fd);
        }
    }
    return g_ms;
}

/* with g_m held: a buffer natp's capture returned */
void mic_copy(const void* buf, size_t size)
{
    struct micshm* ms = micshm();
    const short* sm = (const short*)buf;
    const unsigned keep = g_mic_ch < MICSHM_CHANNELS ? g_mic_ch : MICSHM_CHANNELS;
    size_t frames, f;
    uint32_t w;
    unsigned c;
    if (!ms || g_mic_bps != 2 || !g_mic_ch)
        return;
    if (!g_mic_buffers++)
        lg("microphone: natp's first buffer (%u bytes), copied for nbt_carplay", (unsigned)size);
    ms->rate = g_mic_rate;
    ms->channels = keep;
    frames = size / (2u * g_mic_ch);
    w = ms->wpos;
    for (f = 0; f < frames; ++f, sm += g_mic_ch, ++w) {
        int16_t* d = ms->ring + (w & (MICSHM_FRAMES - 1)) * MICSHM_CHANNELS;
        for (c = 0; c < keep; ++c)
            d[c] = sm[c];
    }
    __asm__ __volatile__("" ::: "memory");
    ms->wpos = w;
    ms->stamp_ms = (uint32_t)now_ms();
}

/* with g_m held: natp's uplink (channel 1 of what it writes to input_stereo_4) for nbt_carplay */
void up_copy(const short* s, unsigned frames, unsigned channels, unsigned rate, long long now)
{
    static long long next_log, sound_ms;
    static int peak, zero_logged;
    static unsigned long long copied;
    struct micshm* ms = micshm();
    uint32_t w;
    unsigned f;
    if (!ms)
        return;
    if (!copied)
        lg("uplink: natp's Bluetooth uplink copied for nbt_carplay (%u Hz)", rate);
    ms->up_rate = rate;
    w = ms->up_wpos;
    for (f = 0; f < frames; ++f, s += channels, ++w) {
        const int v = s[0];
        ms->up_ring[w & (UPSHM_FRAMES - 1)] = (int16_t)v;
        if (v)
            sound_ms = now;
        if (v > peak)
            peak = v;
        else if (-v > peak)
            peak = -v;
    }
    __asm__ __volatile__("" ::: "memory");
    ms->up_wpos = w;
    /* only while it carries something: an uplink of exact zeros (natp muting it without Bluetooth audio, not seen yet)
     * is not taken; nbt_carplay keeps the raw microphones then */
    if (now - sound_ms < 1000) {
        ms->up_stamp_ms = (uint32_t)now;
        zero_logged = 0;
    } else if (!zero_logged) {
        zero_logged = 1;
        lg("uplink: zeros for 1 s, not taken (nbt_carplay keeps the raw microphones)");
    }
    copied += frames;
    if (now >= next_log) {
        next_log = now + 10000;
        lg("uplink: %llu frames copied, peak %d in the last 10 s", copied, peak);
        peak = 0;
    }
}
