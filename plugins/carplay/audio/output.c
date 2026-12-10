/* SPDX-License-Identifier: GPL-3.0-only
 * nbt_carplay: opens and closes the audio outputs of the car */

/* Copyright (C) 2026 Valentin Radu */
#include "plugins/carplay/audio/engine.h"

struct a2i g_a2i;

struct out g_main = {"main", "", 0, 0, 0, 0, 0, 0, 0, 0}, g_prompt = {"prompt", "", 0, 0, 0, 0, 0, 0, 0, 0};

pthread_t g_main_thread, g_prompt_thread;

int g_running, g_prompt_on;

volatile int g_audio_stop;

int g_elsewhere, g_ready;   /* prompts to the prompt output / b8 is built; under g_m */

double g_duck = 1.0;

static int out_open_with(struct out* o, unsigned buffers)
{
    struct a2i_config c;
    int r;
    memset(&c, 0, sizeof(c));
    o->multich = strstr(o->endpoint, "multich") != 0;
    o->rate = o->multich ? MULTI_RATE : STEREO_RATE;
    o->frame_bytes = (o->multich ? MULTI_CHANNELS : 2) * 2;
    o->buffers = buffers;
    c.magic = 0x02000000;
    c.direction = 0;
    c.one = 1;
    c.buffers = buffers;
    c.buffer_bytes = 4096;
    c.channels = o->multich ? MULTI_CHANNELS : 2;
    c.bytes_per_sample = 2;
    c.rate = o->rate;
    c.endpoint = o->endpoint;
    c.interleaved = 1;
    c.cookie = 0x05555555;
    c.timeout_ms = 2000;
    o->h = 0;
    o->primed = 0;
    o->last_write = 0;
    r = g_a2i.open(&o->h, &c);
    if (r || !o->h) {
        say("audio: %s output %s (%u x 4096 bytes, %u ch %u Hz): open failed (%d %s)", o->name, o->endpoint, buffers,
            c.channels, o->rate, r, g_a2i.error ? g_a2i.error(r) : "");
        o->h = 0;
        return -1;
    }
    o->package_ms = 4096 / o->frame_bytes * 1000 / o->rate;
    if (o->package_ms < 1)
        o->package_ms = 1;
    say("audio: %s output %s open (%u x 4096 bytes, %u ch %u Hz)", o->name, o->endpoint, buffers, c.channels, o->rate);
    return 0;
}

int out_open(struct out* o)
{
    if (strstr(o->endpoint, "multich"))   /* f3, see above */
        return out_open_with(o, 11) && out_open_with(o, 3) ? -1 : 0;
    return out_open_with(o, 3);
}

void out_close(struct out* o)
{
    if (o->h) {
        g_a2i.close(&o->h);
        o->h = 0;
        say("audio: %s output closed", o->name);
    }
}

void clamp(int* v)
{
    if (*v > 32767)
        *v = 32767;
    else if (*v < -32768)
        *v = -32768;
}
