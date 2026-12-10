/* SPDX-License-Identifier: GPL-3.0-only
 * nbt_carplay: asks nbt_knob for the telephone connection and waits for it */

/* Copyright (C) 2026 Valentin Radu */
#include "plugins/carplay/calls/telephony.h"

char calls_want_text[16];

unsigned long calls_want_n;

static unsigned long g_want_first;   /* the counter this want began with: older answers are not for it */

long long calls_want_at;

void calls_want(const char* what)   /* worker thread; "" = nothing */
{
    char b[48];
    if (!strcmp(what, calls_want_text) && ms_now() - calls_want_at < 1000)
        return;
    if (strcmp(what, calls_want_text))
        g_want_first = calls_want_n + 1;
    snprintf(calls_want_text, sizeof(calls_want_text), "%s", what);
    calls_want_at = ms_now();
    if (!what[0]) {
        flag_clear(TEL_WANT);
        return;
    }
    snprintf(b, sizeof(b), "%s %lu\n", what, ++calls_want_n);
    flag_set(TEL_WANT, b);
}

/* nbt_knob's answer for `what`: 1 ok, -1 failed (or blocked), 0 not yet. Each answer carries the counter of the
 * want it answers: one to an earlier want (a "call ok" left from the last call) is not taken. */
int calls_have(const char* what)
{
    char b[48], w[16] = "", st[16] = "";
    unsigned long c = 0;
    const int n = file_read(TEL_HAVE, b, sizeof(b) - 1);
    if (n <= 0)
        return 0;
    b[n] = 0;
    if (sscanf(b, "%15s %15s %lu", w, st, &c) < 1)
        return 0;
    if (!strcmp(w, "blocked"))
        return -1;
    if (strcmp(w, what) || c < g_want_first)
        return 0;
    return !strcmp(st, "ok") ? 1 : !strcmp(st, "failed") ? -1 : 0;
}

/* worker thread: waits up to ms for nbt_knob's answer, refreshing the want; 1 ok, -1 failed / timed out, 0 aborted
 * (a DOWN for this path came meanwhile: carried out by the worker next) */
int calls_wait_have(const char* what, unsigned ms, int abort_on)
{
    const long long t0 = ms_now();
    while (!calls_quit) {
        int r, ab;
        calls_want(what);
        r = calls_have(what);
        if (r)
            return r;
        pthread_mutex_lock(&calls_mutex);
        ab = calls_pending & abort_on;
        pthread_mutex_unlock(&calls_mutex);
        if (ab)
            return 0;
        if (ms_now() - t0 >= ms) {
            say("tel: %s: no answer from nbt_knob in %u ms", what, ms);
            return -1;
        }
        sleep_ms(20);
    }
    return 0;
}
