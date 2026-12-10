/* SPDX-License-Identifier: GPL-3.0-only
 * nbt_carplay: the session's phases, its result and the summary line. */

/* Copyright (C) 2026 Valentin Radu */
#include <pthread.h>
#include <stdio.h>
#include "plugins/carplay/carplay.h"
#include "plugins/carplay/util/util.h"
#include "plugins/carplay/util/log_state.h"

/* g_ph: held for a few stores, never across a log line or a call; not taken per frame or per packet, and not by the
 * signal handler (cp_fail has no lock for that reason) */
static pthread_mutex_t g_ph = PTHREAD_MUTEX_INITIALIZER;
static volatile int g_cp_phase;         /* PH_*: the phase the session has reached */
static long long g_ph_at[PH_N];         /* ms_now() when it was reached (0: not reached) */
static long long g_began;
static long long g_pair_ms = -1;
static volatile int g_cp_result;        /* CP_R_*: the first reason for the end */
static int g_stuck_phase = -1;          /* cp_stuck (main thread): the phase its next line is timed for */
static long long g_stuck_next;

void cp_begin(void)
{
    pthread_mutex_lock(&g_ph);
    g_began = g_ph_at[PH_START] = ms_now();
    pthread_mutex_unlock(&g_ph);
}

void cp_phase(int phase)
{
    if (phase <= 0 || phase >= PH_N)
        return;
    pthread_mutex_lock(&g_ph);
    if (phase > g_cp_phase) {
        g_ph_at[phase] = ms_now();
        g_cp_phase = phase;
    }
    pthread_mutex_unlock(&g_ph);
}

int cp_phase_now(void)
{
    return g_cp_phase;
}

void cp_fail(int result)
{
    if (result > 0 && !g_cp_result)
        g_cp_result = result;
}

int cp_cause(int otherwise)
{
    const int r = g_cp_result;
    return r ? r : otherwise;
}

void cp_pair_time(long long ms)
{
    pthread_mutex_lock(&g_ph);
    g_pair_ms = (g_pair_ms < 0 ? 0 : g_pair_ms) + ms;
    pthread_mutex_unlock(&g_ph);
}

/* " name=value" at `at`, left out for a value below 0; the new length (never beyond size - 1) */
static unsigned summary_field(char* out, unsigned size, unsigned at, const char* name, long long v)
{
    int n;
    if (v < 0 || at + 1 >= size)
        return at;
    if (v > 999999999999LL)
        v = 999999999999LL;
    n = snprintf(out + at, size - at, " %s=%lld", name, v);
    return n < 0 ? at : at + (unsigned)n >= size ? size - 1 : at + (unsigned)n;
}

int cp_summary_text(char* out, unsigned size, const struct cp_summary* s)
{
    unsigned at;
    int n;
    if (!size)
        return 0;
    n = snprintf(out, size, "summary: result=%s phase=%s", cp_result_name(s->result), cp_phase_name(s->phase));
    at = n < 0 ? 0 : (unsigned)n >= size ? size - 1 : (unsigned)n;
    at = summary_field(out, size, at, "ran_ms", s->ran_ms);
    at = summary_field(out, size, at, "usb_ms", s->usb_ms);
    at = summary_field(out, size, at, "link_ms", s->link_ms);
    at = summary_field(out, size, at, "pair_ms", s->pair_ms);
    at = summary_field(out, size, at, "iap2_ms", s->iap2_ms);
    at = summary_field(out, size, at, "setup_ms", s->setup_ms);
    at = summary_field(out, size, at, "first_frame_ms", s->first_frame_ms);
    at = summary_field(out, size, at, "frames", s->frames);
    return (int)at;
}

/* from one reached phase to a later one; -1 when either was not reached. With g_ph held. */
static long long phase_span(int from, int to)
{
    return g_ph_at[from] && g_ph_at[to] ? g_ph_at[to] - g_ph_at[from] : -1;
}

void cp_summary(int result, long long frames)
{
    struct cp_summary s;
    char line[280];
    unsigned long long counted;
    const long long now = ms_now();
    pthread_mutex_lock(&g_ph);
    s.result = result;
    s.phase = g_cp_phase;
    s.ran_ms = g_began ? now - g_began : -1;
    s.usb_ms = phase_span(PH_USB_STACK, PH_USB_PIPES);
    s.link_ms = phase_span(PH_USB_PIPES, PH_CARKIT);
    s.pair_ms = g_pair_ms;
    s.iap2_ms = phase_span(PH_CARKIT, PH_CARPLAY_START);
    s.setup_ms = phase_span(PH_CARPLAY_START, PH_AIRPLAY_SETUP);
    s.first_frame_ms = g_began && g_ph_at[PH_VIDEO] ? g_ph_at[PH_VIDEO] - g_began : -1;
    s.frames = frames;
    pthread_mutex_unlock(&g_ph);
    cp_summary_text(line, sizeof(line), &s);
    pthread_mutex_lock(&g_log);
    counted = g_say_counted;
    pthread_mutex_unlock(&g_log);
    if (counted)   /* also those whose call site printed no further line to carry its "(+N more)" */
        say_always("log: %llu repeated lines were counted, not printed", counted);
    say_last("%s", line);
}

void cp_stuck(long long now)
{
    int phase;
    long long at;
    if (g_cp_phase >= PH_VIDEO)
        return;
    pthread_mutex_lock(&g_ph);
    phase = g_cp_phase;
    at = g_ph_at[phase];
    pthread_mutex_unlock(&g_ph);
    if (phase >= PH_VIDEO || !at)
        return;
    if (phase != g_stuck_phase) {
        g_stuck_phase = phase;
        g_stuck_next = at + 30000;
    }
    if (now < g_stuck_next)
        return;
    g_stuck_next = now + 60000;
    say_always("stuck: phase=%s for %lld s", cp_phase_name(phase), (now - at) / 1000);
}
