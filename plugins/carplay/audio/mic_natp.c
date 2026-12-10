/* SPDX-License-Identifier: GPL-3.0-only
 * nbt_carplay: the microphone from natp (the call path's uplink, its uplink and capture in shared memory) */

/* Copyright (C) 2026 Valentin Radu */
#include "plugins/carplay/audio/mic_capture.h"

/* natp's capture, copied by libnbt_a2i_shim.so (calls/callshm/callshm.h); 0 if there is none */
struct micshm* mic_shared(void)
{
    static struct micshm* ms;
    static long long tried;
    if (!ms && ms_now() - tried >= 1000) {
        int fd;
        tried = ms_now();
        fd = shm_open(MICSHM_NAME, O_RDONLY, 0);
        if (fd >= 0) {
            void* p = mmap(0, sizeof(struct micshm), PROT_READ, MAP_SHARED, fd, 0);
            close(fd);
            if (p != MAP_FAILED)
                ms = (struct micshm*)p;
        }
    }
    return ms && ms->magic == MICSHM_MAGIC ? ms : 0;
}

/* the CarPlay-only call mode's call: natp's uplink, or silence */
void mic_from_call_plan(struct mic_state* x, const struct mic_env* e)
{
    unsigned rate = 0;
    int k;
    const long long now = ms_now();
    if (x->h) {
        x->a.stop(x->h);
        x->a.close(&x->h);
        x->h = 0;
        mic_capturing = 0;
        x->prepro = 0;
        flag_clear(SIRI_MIC_WANT);   /* nbt_knob removes Siri's scenario */
        say("mic: the call plan holds the microphone: our capture closed");
    }
    k = tel_uplink_read(&x->tel_pos, x->tmp, 512, &rate);
    if (k > 0) {
        const int gain = x->m.gain;
        if (!x->tel_up)
            say("mic: natp's uplink from the call path (%u Hz), gain %d", rate, e->hf_gain);
        x->tel_up = 1;
        x->m.gain = e->hf_gain;
        mic_samples(&x->m, x->tmp, (size_t)k, 1, rate);
        x->m.gain = gain;
        x->tel_frames += (unsigned long long)k;
        x->tel_fed = now;
        return;
    }
    if (now - x->tel_fed >= 40) {   /* nothing for 40 ms: 20 ms of silence at the iPhone's rate */
        const unsigned n = (unsigned)mic_rate / 50;
        unsigned i;
        for (i = 0; i < n && i < 512; ++i)
            x->tmp[i] = 0;
        mic_samples(&x->m, x->tmp, i, 1, (unsigned)mic_rate);
        x->tel_fed = now - 20;
        ++x->tel_pads;
    }
    sleep_ms(5);
}

/* natp's uplink during a CarPlay call */
void mic_from_uplink(struct mic_state* x, const struct mic_env* e, struct micshm* ms)
{
    const uint32_t w = ms->up_wpos;
    const unsigned rate = ms->up_rate;
    const int gain = x->m.gain;
    if (!x->up) {
        x->up = 1;
        x->shared = 1;
        x->upos = w - 2048;
        say("mic: natp's uplink (echo cancelled, noise reduced, %u Hz), gain %d", rate, e->hf_gain);
    }
    if ((int)(w - x->upos) < 0 || (int)(w - x->upos) > (int)UPSHM_FRAMES / 2)
        x->upos = w - 2048;
    x->m.gain = e->hf_gain;
    while ((int)(w - x->upos) > 0) {
        unsigned k = 0;
        while (k < 512 && (int)(w - x->upos) > 0)
            x->tmp[k++] = ms->up_ring[x->upos++ & (UPSHM_FRAMES - 1)];
        mic_samples(&x->m, x->tmp, k, 1, rate);
        x->up_frames += k;
    }
    x->m.gain = gain;
    sleep_ms(5);
}

/* natp's capture, whenever it runs (only one of the two gets the bus) */
void mic_from_natp_capture(struct mic_state* x, struct micshm* ms)
{
    const uint32_t w = ms->wpos, age = (uint32_t)ms_now() - ms->stamp_ms;
    const unsigned ch = ms->channels, rate = ms->rate;
    if (age < 300 && ch >= 1 && ch <= MICSHM_CHANNELS && rate >= 8000) {
        int lag;
        if (!x->shared) {
            x->shared = 1;
            x->rpos = w - 1024;
            say("mic: taken from the car's hands-free capture (natp, %u Hz %u ch)", rate, ch);
        }
        lag = (int)(w - x->rpos);
        if (lag < 0 || lag > (int)MICSHM_FRAMES / 2)
            x->rpos = w - 1024;
        while ((int)(w - x->rpos) > 0) {
            unsigned k = 0, f;
            while (k < 512 && (int)(w - x->rpos) > 0) {
                const int16_t* src = ms->ring + (x->rpos & (MICSHM_FRAMES - 1)) * MICSHM_CHANNELS;
                for (f = 0; f < ch; ++f)
                    x->tmp[k * ch + f] = src[f];
                ++k;
                ++x->rpos;
            }
            mic_samples(&x->m, x->tmp, k, ch, rate);
            x->shared_frames += k;
        }
    } else if (x->shared) {
        x->shared = 0;
        say("mic: the hands-free capture stopped (%llu frames taken)", x->shared_frames);
    }
}
