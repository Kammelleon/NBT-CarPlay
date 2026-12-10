/* SPDX-License-Identifier: GPL-3.0-only
 * nbt_carplay: the threads that feed the main and the prompt output */

/* Copyright (C) 2026 Valentin Radu */
#include "plugins/carplay/audio/engine.h"

static int car_source(void);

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

void* main_thread(void* arg)
{
    long long next = ms_now() + 30000, next_want = 0, retry_open = 0;
    void (*fill)(short*, unsigned) = g_main.multich ? fill_multi : mix_main;
    static short discard[2 * 960];   /* 20 ms at 48 kHz, the highest mix rate */
    (void)arg;
    raise_priority();
    while (!g_audio_stop) {
        const long long now = ms_now();
        if (g_main.multich && now >= next_want) {
            const int want = main_wanted();
            next_want = now + 20;
            if (want && !g_main.h && now >= retry_open) {
                memset(&g_rs, 0, sizeof(g_rs));
                lim_reset(&g_main_lim, (double)g_gain_q12 / 4096.0);
                g_m_fade = g_m_last_l = g_m_last_r = g_m_tail_l = g_m_tail_r = 0.0;
                pthread_mutex_lock(&g_m);
                g_media_cut = 0;
                pthread_mutex_unlock(&g_m);
                if (out_open(&g_main) == 0) {
                    flag_set(OUT_OPEN_FLAG, g_main.endpoint);
                    say("audio: main output opened on demand (f3 active/requested)");
                } else {
                    retry_open = now + 250;
                }
            } else if (!want && g_main.h) {
                flag_clear(OUT_OPEN_FLAG);
                out_close(&g_main);
                memset(&g_rs, 0, sizeof(g_rs));
                lim_reset(&g_main_lim, (double)g_gain_q12 / 4096.0);
                g_m_fade = g_m_last_l = g_m_last_r = g_m_tail_l = g_m_tail_r = 0.0;
                pthread_mutex_lock(&g_m);
                g_media_cut = 0;
                pthread_mutex_unlock(&g_m);
                say("audio: main output closed (another car source active)");
            }
        }
        if (g_main.h) {
            pump(&g_main, fill);
        } else {
            mix_main(discard, (unsigned)RATE / 50);   /* 20 ms: drain queues so media never backs up */
            sleep_ms(20);
        }
        if (ms_now() >= next) {
            int i;
            next = ms_now() + 30000;
            pthread_mutex_lock(&g_m);
            for (i = 0; i < Q_N; ++i)
                if (g_q[i].in)
                    say("audio: %s: in %llu out %llu queued %u dry %llu dropped %llu frames", g_q[i].name,
                        g_q[i].in, g_q[i].out, g_q[i].count, g_q[i].dry, g_q[i].dropped);
            pthread_mutex_unlock(&g_m);
        }
    }
    return 0;
}

/* the car's main source from nbt_knob: -1 unknown, -2 none */
static int car_source(void)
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

void* prompt_thread(void* arg)
{
    int requested = 0, gave_up = 0, mute_on_prompt = 0;
    long long requested_at = 0, last_prompt = 0, next = 0, next_mute = 0;
    (void)arg;
    raise_priority();
    while (!g_audio_stop) {
        const long long now = ms_now();
        if (now >= next) {
            int src, ours, pending, want;
            next = now + 50;
            if (now >= next_mute) {
                next_mute = now + 1000;
                mute_on_prompt = access(PROMPT_MUTE_FILE, F_OK) == 0;
            }
            src = car_source();
            ours = !mute_on_prompt && (src == -1 || src == (int)g_opt.aux_source);
            pthread_mutex_lock(&g_m);
            pending = g_q[Q_PROMPT].count || now - g_q[Q_PROMPT].last_in < 300;
            if (pending)
                last_prompt = now;
            if (!pending && !requested && now - last_prompt >= 800) {
                g_elsewhere = !ours;   /* decided between prompts only */
                gave_up = 0;
            }
            want = g_elsewhere && !gave_up && (pending || now - last_prompt < 800);
            pthread_mutex_unlock(&g_m);
            if (want && !requested) {
                flag_set(PROMPT_REQUEST, 0);
                requested = 1;
                requested_at = now;
                say("audio: prompt while source %02x plays: b8 requested", src < 0 ? 0xff : src);
                if (!g_prompt.h) {
                    memset(&g_prompt_rs, 0, sizeof(g_prompt_rs));
                    out_open(&g_prompt);
                }
            }
            if (requested) {
                const int ready = access(PROMPT_READY, F_OK) == 0;
                pthread_mutex_lock(&g_m);
                if (ready && !g_ready)
                    say("audio: b8 built after %lld ms", now - requested_at);
                g_ready = ready && g_prompt.h;
                if (!ready && now - requested_at > 2500 && !gave_up) {
                    gave_up = 1;
                    g_elsewhere = 0;
                    say("audio: b8 not built within 2.5 s: prompts on the main output");
                }
                pthread_mutex_unlock(&g_m);
            }
            if (requested && !want) {
                flag_clear(PROMPT_REQUEST);
                requested = 0;
                pthread_mutex_lock(&g_m);
                g_ready = 0;
                pthread_mutex_unlock(&g_m);
                out_close(&g_prompt);
                say("audio: prompt over, b8 released");
            }
        }
        if (g_prompt.h)
            pump(&g_prompt, RATE == STEREO_RATE ? mix_prompt : fill_prompt);
        else
            sleep_ms(20);
    }
    if (requested)
        flag_clear(PROMPT_REQUEST);
    out_close(&g_prompt);
    return 0;
}
