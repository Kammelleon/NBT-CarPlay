/* SPDX-License-Identifier: GPL-3.0-only
 * nbt_carplay: the call writer, paces the iPhone's voice into the car's /input_mono_3 */

/* Copyright (C) 2026 Valentin Radu */
#include "plugins/carplay/calls/telephony.h"

static int g_call_err_step, g_call_err_rc;   /* the last failure: 1 GetNotification, 2 GetBuffer, 3 Out_Write */

#define A2I_ERR_STOPPED 22

static int call_write_one(void)   /* 0 written, -1 failed */
{
    void* b = 0;
    size_t size = 0;
    int rc = calls_a2i.buffer(calls_call.out, &b, &size);
    if (rc || !b || !size) {
        g_call_err_step = 2;
        g_call_err_rc = rc;
        return -1;
    }
    calls_jb_take((short*)b, (unsigned)(size / 2));
    rc = calls_a2i.write(calls_call.out, b, size, 0);
    if (rc) {
        g_call_err_step = 3;
        g_call_err_rc = rc;
        return -1;
    }
    ++calls_call.written;
    return 0;
}

/* diagnostics: the first failure's step and code, and when the writes are taken again, in ms from 090 */
static void call_fail_log(unsigned fails)
{
    static const char* const steps[] = {"?", "GetNotification", "GetBuffer", "Out_Write"};
    const long long up = calls_call.focus_at;
    say("tel: call: /input_mono_3 write failing (%s %d %s), %s", steps[g_call_err_step & 3], g_call_err_rc,
        calls_a2i.error ? calls_a2i.error(g_call_err_rc) : "", up ? "after 090" : "before 090");
    (void)fails;
}

/* priming: 4 + 10 frames as fast as they are taken (within 1 s); -1: the link is dead */
static int call_prime(void)
{
    const long long until = ms_now() + 1000;
    unsigned done = 0;
    while (!calls_call.stop && done < 14 && ms_now() < until) {
        if (call_write_one()) {
            sleep_ms(1);
            continue;
        }
        ++done;
    }
    if (done < 14) {
        say("tel: call: /input_mono_3 took only %u of 14 priming frames: dead", done);
        calls_call.dead = 1;
        return -1;
    }
    calls_call.primed = 1;
    return 0;
}

/* frame k's time from t0; 1: it is more than 1 ms ahead (slept) */
static int call_pace(long long* t0, long long* k, long long frame_us)
{
    struct timespec ts;
    long long now_us, due_us;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    now_us = (long long)ts.tv_sec * 1000000 + ts.tv_nsec / 1000;
    if (!*t0)
        *t0 = now_us;
    due_us = *t0 + *k * frame_us;
    if (due_us > now_us) {
        const long long w = due_us - now_us;
        if (w > 1000) {
            sleep_ms((unsigned)(w / 1000));
            return 1;
        }
    } else if (now_us - due_us > 4 * frame_us) {   /* more than 4 frames late: not in a burst, from now on */
        *t0 = now_us;
        *k = 0;
    }
    return 0;
}

static int call_notification(unsigned* restarts)
{
    int nrc = calls_a2i.notification(calls_call.out);
    if (nrc) {
        g_call_err_step = 1;
        g_call_err_rc = nrc;
        if (nrc == A2I_ERR_STOPPED) {   /* the transfer stopped: Start again (as after the first "no buffer") */
            const int src = calls_a2i.start(calls_call.out);
            if ((*restarts)++ < 5)
                say("tel: call: /input_mono_3 stopped: started again (%d)", src);
        }
    }
    return nrc;
}

static void call_back_log(unsigned fails)
{
    const long long up = calls_call.focus_at;
    if (up)
        say("tel: call: /input_mono_3 takes the writes again after %u failures, %lld ms after 090", fails,
            ms_now() - up);
    else
        say("tel: call: /input_mono_3 takes the writes again after %u failures (before 090)", fails);
}

void* call_writer(void* arg)
{
    const long long frame_us = (long long)CALL_FRAME * 1000000 / calls_nad_rate;
    long long t0 = 0, k = 0;
    unsigned fails = 0, streaks = 0, restarts = 0;   /* streaks: failure runs logged (5 per call) */
    (void)arg;
    if (call_prime())
        return 0;
    while (!calls_call.stop) {
        int nrc;
        if (call_pace(&t0, &k, frame_us))
            continue;
        nrc = call_notification(&restarts);
        if (nrc != 0 || call_write_one()) {
            if (!fails && streaks < 5)
                call_fail_log(fails);
            ++calls_call.fails;
            if (++fails >= 50 && call_may_die()) {
                say("tel: call: 50 writes failed in a row: /input_mono_3 is dead");
                calls_call.dead = 1;
                break;
            }
        } else {
            if (fails && streaks++ < 5)
                call_back_log(fails);
            fails = 0;
        }
        ++k;
    }
    return 0;
}
