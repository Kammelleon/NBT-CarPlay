/* SPDX-License-Identifier: GPL-3.0-only
 * nbt_carplay: the call audio to and from the car's A2I */

/* Copyright (C) 2026 Valentin Radu */
#include "plugins/carplay/calls/telephony.h"

static int g_call_err_step, g_call_err_rc;   /* the last failure: 1 GetNotification, 2 GetBuffer, 3 Out_Write */

#define A2I_ERR_TIMEOUT 21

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

static int call_may_die(void);

static void* call_writer(void* arg)
{
    const long long frame_us = (long long)CALL_FRAME * 1000000 / calls_nad_rate;
    long long t0 = 0, k = 0;
    unsigned fails = 0, streaks = 0, restarts = 0;   /* streaks: failure runs logged (5 per call) */
    (void)arg;
    {   /* priming: 4 + 10 frames as fast as they are taken (within 1 s) */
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
            return 0;
        }
        calls_call.primed = 1;
    }
    while (!calls_call.stop) {
        struct timespec ts;
        long long now_us, due_us;
        clock_gettime(CLOCK_MONOTONIC, &ts);
        now_us = (long long)ts.tv_sec * 1000000 + ts.tv_nsec / 1000;
        if (!t0)
            t0 = now_us;
        due_us = t0 + k * frame_us;
        if (due_us > now_us) {
            const long long w = due_us - now_us;
            if (w > 1000) {
                sleep_ms((unsigned)(w / 1000));
                continue;
            }
        } else if (now_us - due_us > 4 * frame_us) {   /* more than 4 frames late: not in a burst, from now on */
            t0 = now_us;
            k = 0;
        }
        int nrc = calls_a2i.notification(calls_call.out);
        if (nrc) {
            g_call_err_step = 1;
            g_call_err_rc = nrc;
            if (nrc == A2I_ERR_STOPPED) {   /* the transfer stopped: Start again (as after the first "no buffer") */
                const int src = calls_a2i.start(calls_call.out);
                if (restarts++ < 5)
                    say("tel: call: /input_mono_3 stopped: started again (%d)", src);
            }
        }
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
            if (fails && streaks++ < 5) {
                const long long up = calls_call.focus_at;
                if (up)
                    say("tel: call: /input_mono_3 takes the writes again after %u failures, %lld ms after 090", fails,
                        ms_now() - up);
                else
                    say("tel: call: /input_mono_3 takes the writes again after %u failures (before 090)", fails);
            }
            fails = 0;
        }
        ++k;
    }
    return 0;
}

static int nad_open(void** h, const char* endpoint, int capture);

#define CALL_UP_START_MS 3000

#define CALL_DEAD_AFTER_UP_MS 2000

static int call_may_die(void)   /* the focus has been up long enough for a failing link to mean a dead one */
{
    const long long up = calls_call.focus_at;
    return up && ms_now() - up >= CALL_DEAD_AFTER_UP_MS;
}

static void* call_capture(void* arg)
{
    const long long t0 = ms_now();
    unsigned timeouts = 0;
    (void)arg;
    while (!calls_call.stop) {
        void* b = 0;
        size_t size = 0;
        const short* s;
        unsigned i, k;
        uint32_t w;
        const int nrc = calls_a2i.notification(calls_call.in);
        if (nrc != 0) {
            if (timeouts < 3 || nrc != A2I_ERR_TIMEOUT)
                say("tel: call: /output_mono_3 GetNotification %d %s (%s, %llu samples)", nrc,
                    calls_a2i.error ? calls_a2i.error(nrc) : "", calls_call.focus_at ? "after 090" : "before 090", calls_call.captured);
            if (nrc == A2I_ERR_TIMEOUT && !call_may_die() && ms_now() - t0 < CALL_UP_START_MS + 8000) {
                ++timeouts;
                continue;
            }
            if (nrc == A2I_ERR_TIMEOUT && calls_call.captured && ms_now() - calls_call.up_at < 1000) {
                ++timeouts;
                continue;
            }
            say("tel: call: /output_mono_3 GetNotification failed after %llu samples (%u timeouts): dead",
                calls_call.captured, timeouts);
            calls_call.dead = 1;
            break;
        }
        if (calls_a2i.buffer(calls_call.in, &b, &size) || !b || !size)
            continue;
        s = (const short*)b;
        k = (unsigned)(size / 2);
        w = calls_call.up_w;
        for (i = 0; i < k; ++i)
            calls_call.uplink[(w + i) % UPLINK_N] = s[i];
        __asm__ __volatile__("" ::: "memory");
        calls_call.up_w = w + k;
        calls_call.up_at = ms_now();
        if (!calls_call.captured)
            say("tel: call: natp's uplink comes (/output_mono_3, %u samples per buffer, %lld ms, %u timeouts before, "
                "%lld ms after 090)", k, ms_now() - t0, timeouts, calls_call.focus_at ? ms_now() - calls_call.focus_at : -1LL);
        calls_call.captured += k;
    }
    return 0;
}

/* the iPhone's microphone during the call (audio/mic.c): natp's uplink since *pos, at most max samples; the rate in
 * *rate; 0 = nothing new (-1: no uplink running) */
int tel_uplink_read(unsigned* pos, short* out, unsigned max, unsigned* rate)
{
    uint32_t w;
    unsigned k = 0;
    if (!calls_on || !calls_call.ct_on)
        return -1;
    w = calls_call.up_w;
    if ((int)(w - *pos) < 0 || w - *pos > UPLINK_N / 2)
        *pos = w;   /* new, or too far behind */
    while (k < max && *pos != w)
        out[k++] = calls_call.uplink[(*pos)++ % UPLINK_N];
    *rate = calls_nad_rate;
    return (int)k;
}

static void call_close(void)
{
    calls_call.stop = 1;
    if (calls_call.ct_on)   /* the capture thread may have opened /output_mono_3 again (call_capture) */
        pthread_join(calls_call.ct, 0);
    calls_call.ct_on = 0;
    if (calls_call.in) {   /* /output_mono_3 first: an eCall / telematics call needs that bus */
        calls_a2i.stop(calls_call.in);
        calls_a2i.close(&calls_call.in);
        calls_call.in = 0;
        say("tel: call: /output_mono_3 closed (%llu samples of natp's uplink)", calls_call.captured);
    }
    if (calls_call.wt_on) {
        pthread_join(calls_call.wt, 0);
        calls_call.wt_on = 0;
    }
    if (calls_call.out) {
        calls_a2i.stop(calls_call.out);
        calls_a2i.close(&calls_call.out);
        calls_call.out = 0;
        say("tel: call: /input_mono_3 closed (%llu frames, %llu failed; jitter buffer: %llu gaps, %llu trims, "
            "%llu samples dropped)", calls_call.written, calls_call.fails, calls_call.gaps, calls_call.trims, calls_call.dropped);
    }
}

static int nad_open(void** h, const char* endpoint, int capture)
{
    struct a2i_config c;
    int r;
    memset(&c, 0, sizeof(c));
    c.magic = 0x02000000;
    c.direction = capture ? 1 : 0;
    c.one = 1;
    c.buffers = 4;
    c.buffer_bytes = CALL_FRAME * 2;
    c.channels = 1;
    c.bytes_per_sample = 2;
    c.rate = calls_nad_rate;
    c.endpoint = endpoint;
    c.interleaved = 0;
    c.cookie = 0x0ABABABA;
    c.timeout_ms = 150;
    *h = 0;
    r = calls_a2i.open(h, &c);
    if (r || !*h) {
        say("tel: call: %s not opened (%d %s)", endpoint, r, calls_a2i.error ? calls_a2i.error(r) : "");
        *h = 0;
        return -1;
    }
    return 0;
}

/* -1 failed, 0 aborted, 1 up */
int calls_up(void)
{
    const long long t0 = ms_now();
    int r;
    void* b = 0;
    size_t size = 0;
    pthread_mutex_lock(&calls_call.m);
    calls_call.rd = calls_call.n = calls_call.pos = calls_call.accn = 0;
    calls_call.prev = calls_call.playing = 0;
    calls_call.acc = 0;
    calls_call.gaps = calls_call.trims = calls_call.dropped = 0;
    pthread_mutex_unlock(&calls_call.m);
    calls_call.stop = calls_call.dead = calls_call.primed = 0;
    calls_call.focus_at = 0;
    calls_call.written = calls_call.fails = calls_call.captured = 0;
    say("tel: call: asking nbt_knob for natp's scenario AmxHandsfree_NAD");
    r = calls_wait_have("scenario", 6000, CPA_CALL_DOWN);
    if (r <= 0)
        return r;
    if (nad_open(&calls_call.in, "/output_mono_3", 1) || calls_a2i.start(calls_call.in))
        return -1;
    calls_call.ct_on = !pthread_create(&calls_call.ct, 0, call_capture, 0);
    if (!calls_call.ct_on)
        return -1;
    if (nad_open(&calls_call.out, "/input_mono_3", 0))
        return -1;
    if (calls_a2i.buffer(calls_call.out, &b, &size) || !b || !size)   /* "no buffer" before the start */
        calls_a2i.start(calls_call.out);
    else {   /* a buffer already: the first frame */
        calls_jb_take((short*)b, (unsigned)(size / 2));
        calls_a2i.write(calls_call.out, b, size, 0);
    }
    calls_call.wt_on = !pthread_create(&calls_call.wt, 0, call_writer, 0);
    if (!calls_call.wt_on)
        return -1;
    while (!calls_call.primed && !calls_call.dead && ms_now() - t0 < 8000)
        sleep_ms(5);
    if (!calls_call.primed)
        return -1;
    say("tel: call: the NAD links run (%u Hz), asking nbt_knob for the focus (0x15, 0x01)", calls_nad_rate);
    r = calls_wait_have("call", 7000, CPA_CALL_DOWN);
    if (r <= 0)
        return r;
    calls_call.focus_at = ms_now();
    say("tel: call: up (connection 090) %lld ms after the telephony stream (%llu writes failed before)", ms_now() - t0,
        calls_call.fails);
    return 1;
}

void calls_down(void)
{
    call_close();
    if (!strcmp(calls_want_text, "scenario") || !strcmp(calls_want_text, "call"))
        calls_want("");
}
