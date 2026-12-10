/* SPDX-License-Identifier: GPL-3.0-only
 * nbt_carplay: the microphone loop, picks natp's sound or our capture and opens ours again when it is lost */

/* Copyright (C) 2026 Valentin Radu */
#include "plugins/carplay/audio/mic_capture.h"

static void mic_stop_own(struct mic_state* x)
{
    x->a.stop(x->h);
    x->a.close(&x->h);
    x->h = 0;
}

/* nonzero: open or start failed */
static int mic_open_start(struct mic_state* x)
{
    return x->a.open(&x->h, &x->c) || !x->h || x->a.start(x->h);
}

static void mic_close_failed_open(struct mic_state* x)
{
    if (x->h)
        x->a.close(&x->h);
    x->h = 0;
}

/* these return -1 when the loop ends, 0 when it goes on */
static int mic_reopen_after_call_plan(struct mic_state* x, const struct mic_env* e)
{
    mic_use_raw(x, e);
    if (mic_open_start(x)) {
        say("mic: open after the call plan failed");
        mic_close_failed_open(x);
        return -1;
    }
    mic_capturing = 1;
    say("mic: the call plan let go: our capture (%s) again", x->c.endpoint);
    x->last = ms_now();
    return 0;
}

static int mic_leave_siri(struct mic_state* x, const struct mic_env* e)
{
    say("mic: Siri: natp's noise-reduced microphone taken back, raw microphones");
    mic_stop_own(x);
    x->prepro = 0;
    mic_use_raw(x, e);
    if (mic_open_start(x)) {
        say("mic: open again failed");
        mic_close_failed_open(x);
        return -1;
    }
    x->last = ms_now();
    return 0;
}

static int mic_reopen_quiet(struct mic_state* x)
{
    mic_stop_own(x);
    sleep_ms(300);
    if (mic_closing || g_stop)
        return -1;
    ++x->reopens;
    if (mic_open_start(x)) {
        say("mic: open again failed");
        mic_close_failed_open(x);
        return -1;
    }
    if (x->reopens <= 3 || x->reopens % 20 == 0)
        say("mic: nothing for 1.5 s, opened again (%d)", x->reopens);
    x->last = ms_now();
    return 0;
}

static void mic_from_own(struct mic_state* x)
{
    void* buf = 0;
    size_t size = 0;
    if (x->a.notification(x->h)) {
        sleep_ms(1);
        return;
    }
    if (x->a.buffer(x->h, &buf, &size) || !buf || !size)
        return;
    if (!x->buffers++ || x->reopens)
        say("mic: %s buffer (%u bytes)%s", x->buffers == 1 ? "first" : "a", (unsigned)size,
            x->reopens ? " after opening again" : "");
    x->reopens = 0;
    x->last = ms_now();
    mic_samples(&x->m, (const short*)buf, size / (2 * x->cur_ch), x->cur_ch, x->cur_rate);
}

void mic_loop(struct mic_state* x, const struct mic_env* e)
{
    while (!mic_closing && !g_stop) {
        struct micshm* ms;
        if (tel_mic_held()) {
            mic_from_call_plan(x, e);
            continue;
        }
        if (!x->h) {   /* the call plan let go (the call is over, or its path failed): our capture again */
            if (mic_reopen_after_call_plan(x, e))
                break;
            continue;
        }
        /* nbt_knob took the scenario back (a BMW call): raw microphones */
        if (x->prepro && ms_now() >= x->next_check) {
            x->next_check = ms_now() + 200;
            if (access(SIRI_MIC_OK, F_OK)) {
                if (mic_leave_siri(x, e))
                    break;
                continue;
            }
        }
        ms = x->prepro ? 0 : mic_shared();   /* natp's capture during the scenario is the raw one: not taken */
        if (ms && ms->version >= 2 && ms->up_rate >= 8000 &&
            (uint32_t)ms_now() - ms->up_stamp_ms < 300) {   /* natp's uplink during a CarPlay call: preferred */
            mic_from_uplink(x, e, ms);
            continue;
        }
        if (x->up) {
            x->up = 0;
            say("mic: natp's uplink stopped (%llu frames taken)", x->up_frames);
        }
        if (ms)
            mic_from_natp_capture(x, ms);
        /* nothing: the microphone is held elsewhere; open it again */
        if (!x->shared && ms_now() - x->last > 1500) {
            if (mic_reopen_quiet(x))
                break;
            continue;
        }
        if (x->shared) {  /* ours gets nothing meanwhile; its GetNotification would wait 2 s */
            sleep_ms(5);
            continue;
        }
        mic_from_own(x);
    }
}
