/* SPDX-License-Identifier: GPL-3.0-only
 * nbt_carplay: the thread that feeds the main output, and the car source both output threads follow */

/* Copyright (C) 2026 Valentin Radu */
#include "plugins/carplay/audio/engine.h"

static int main_wanted(void)
{
    int src;
    if (!g_main.multich)
        return 1;
    if (access(OUT_WANT_FLAG, F_OK) == 0)
        return 1;
    src = car_source();
    if (src == (int)g_opt.aux_source)
        return 1;
    if (src == -1 && access(AUX_SOURCE_FILE, F_OK) != 0)
        return 1;   /* standalone run without nbt_knob */
    return 0;
}

static void main_mix_reset(void)
{
    memset(&g_rs, 0, sizeof(g_rs));
    lim_reset(&g_main_lim, (double)g_gain_q12 / 4096.0);
    g_m_fade = g_m_last_l = g_m_last_r = g_m_tail_l = g_m_tail_r = 0.0;
    pthread_mutex_lock(&g_m);
    g_media_cut = 0;
    pthread_mutex_unlock(&g_m);
}

/* the main output open while the car plays our source, closed while another one plays */
static void main_follow_source(long long now, long long* next_want, long long* retry_open)
{
    const int want = main_wanted();
    *next_want = now + 20;
    if (want && !g_main.h && now >= *retry_open) {
        main_mix_reset();
        if (out_open(&g_main) == 0) {
            flag_set(OUT_OPEN_FLAG, g_main.endpoint);
            say("audio: main output opened on demand (f3 active/requested)");
        } else {
            *retry_open = now + 250;
        }
    } else if (!want && g_main.h) {
        flag_clear(OUT_OPEN_FLAG);
        out_close(&g_main);
        main_mix_reset();
        say("audio: main output closed (another car source active)");
    }
}

static void queue_stats_log(void)
{
    int i;
    pthread_mutex_lock(&g_m);
    for (i = 0; i < Q_N; ++i)
        if (g_q[i].in)
            say("audio: %s: in %llu out %llu queued %u dry %llu dropped %llu frames", g_q[i].name,
                g_q[i].in, g_q[i].out, g_q[i].count, g_q[i].dry, g_q[i].dropped);
    pthread_mutex_unlock(&g_m);
}

void* main_thread(void* arg)
{
    long long next = ms_now() + 30000, next_want = 0, retry_open = 0;
    void (*fill)(short*, unsigned) = g_main.multich ? fill_multi : mix_main;
    static short discard[2 * 960];   /* 20 ms at 48 kHz, the highest mix rate */
    (void)arg;
    raise_priority();
    while (!g_audio_stop) {
        const long long now = ms_now();
        if (g_main.multich && now >= next_want)
            main_follow_source(now, &next_want, &retry_open);
        if (g_main.h) {
            pump(&g_main, fill);
        } else {
            mix_main(discard, (unsigned)RATE / 50);   /* 20 ms: drain queues so media never backs up */
            sleep_ms(20);
        }
        if (ms_now() >= next) {
            next = ms_now() + 30000;
            queue_stats_log();
        }
    }
    return 0;
}

/* the car's main source from nbt_knob: -1 unknown, -2 none */
int car_source(void)
{
    char b[16];
    const int n = file_read(SOURCE_FILE, b, sizeof(b) - 1);
    if (n <= 0)
        return -1;
    b[n] = 0;
    if (!strncmp(b, "none", 4))
        return -2;
    return (int)strtoul(b, 0, 16);
}
