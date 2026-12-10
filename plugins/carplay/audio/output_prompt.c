/* SPDX-License-Identifier: GPL-3.0-only
 * nbt_carplay: the thread that feeds the prompt output over connection b8 while another source plays */

/* Copyright (C) 2026 Valentin Radu */
#include "plugins/carplay/audio/engine.h"

struct prompt_state {
    int requested, gave_up, mute_on_prompt;
    long long requested_at, last_prompt, next_mute;
};

/* decides between prompts where they go (g_elsewhere); returns whether they want b8 now, src the car's source */
static int update_prompt_routing(struct prompt_state* ps, long long now, int* src)
{
    int ours, pending, want;
    if (now >= ps->next_mute) {
        ps->next_mute = now + 1000;
        ps->mute_on_prompt = access(PROMPT_MUTE_FILE, F_OK) == 0;
    }
    *src = car_source();
    ours = !ps->mute_on_prompt && (*src == -1 || *src == (int)g_opt.aux_source);
    pthread_mutex_lock(&g_m);
    pending = g_q[Q_PROMPT].count || now - g_q[Q_PROMPT].last_in < 300;
    if (pending)
        ps->last_prompt = now;
    if (!pending && !ps->requested && now - ps->last_prompt >= 800) {
        g_elsewhere = !ours;   /* decided between prompts only */
        ps->gave_up = 0;
    }
    want = g_elsewhere && !ps->gave_up && (pending || now - ps->last_prompt < 800);
    pthread_mutex_unlock(&g_m);
    return want;
}

static void prompt_request(struct prompt_state* ps, long long now, int src)
{
    flag_set(PROMPT_REQUEST, 0);
    ps->requested = 1;
    ps->requested_at = now;
    say("audio: prompt while source %02x plays: b8 requested", src < 0 ? 0xff : src);
    if (!g_prompt.h) {
        memset(&g_prompt_rs, 0, sizeof(g_prompt_rs));
        out_open(&g_prompt);
    }
}

static void prompt_check_ready(struct prompt_state* ps, long long now)
{
    const int ready = access(PROMPT_READY, F_OK) == 0;
    pthread_mutex_lock(&g_m);
    if (ready && !g_ready)
        say("audio: b8 built after %lld ms", now - ps->requested_at);
    g_ready = ready && g_prompt.h;
    if (!ready && now - ps->requested_at > 2500 && !ps->gave_up) {
        ps->gave_up = 1;
        g_elsewhere = 0;
        say("audio: b8 not built within 2.5 s: prompts on the main output");
    }
    pthread_mutex_unlock(&g_m);
}

static void prompt_release(struct prompt_state* ps)
{
    flag_clear(PROMPT_REQUEST);
    ps->requested = 0;
    pthread_mutex_lock(&g_m);
    g_ready = 0;
    pthread_mutex_unlock(&g_m);
    out_close(&g_prompt);
    say("audio: prompt over, b8 released");
}

void* prompt_thread(void* arg)
{
    struct prompt_state ps;
    long long next = 0;
    ps.requested = ps.gave_up = ps.mute_on_prompt = 0;
    ps.requested_at = ps.last_prompt = ps.next_mute = 0;
    (void)arg;
    raise_priority();
    while (!g_audio_stop) {
        const long long now = ms_now();
        if (now >= next) {
            int src, want;
            next = now + 50;
            want = update_prompt_routing(&ps, now, &src);
            if (want && !ps.requested)
                prompt_request(&ps, now, src);
            if (ps.requested)
                prompt_check_ready(&ps, now);
            if (ps.requested && !want)
                prompt_release(&ps);
        }
        if (g_prompt.h)
            pump(&g_prompt, RATE == STEREO_RATE ? mix_prompt : fill_prompt);
        else
            sleep_ms(20);
    }
    if (ps.requested)
        flag_clear(PROMPT_REQUEST);
    out_close(&g_prompt);
    return 0;
}
