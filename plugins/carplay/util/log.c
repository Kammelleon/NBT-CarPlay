/* SPDX-License-Identifier: GPL-3.0-only
 * nbt_carplay: the log: lines with a repeat limit, and hexdumps. */

/* Copyright (C) 2026 Valentin Radu */
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <time.h>
#include "plugins/carplay/carplay.h"
#include "plugins/carplay/util/util.h"
#include "core/contract/ram3_screen.h"
#include "plugins/carplay/util/log_state.h"

pthread_mutex_t g_log = PTHREAD_MUTEX_INITIALIZER;
static int g_log_over;   /* the summary line is out: nothing is printed after it */

#ifndef SAY_SITES
#define SAY_SITES 1024   /* the program has about 350 say() lines */
#endif
#ifndef SAY_BURST
#define SAY_BURST 16
#endif

static struct say_site {
    const char* fmt;
    long long at;          /* ms: the lines left were last added to then */
    unsigned left, more;   /* lines it may still print now; lines counted since its last printed one */
} g_site[SAY_SITES];
unsigned long long g_say_counted;   /* lines counted instead of printed, the whole run */

/* 1 = print this line (*more: lines of this call site counted since its last printed one), 0 = it is counted.
 * With g_log held. */
static int say_gate(const char* fmt, long long now, unsigned* more)
{
    unsigned k, i = (unsigned)(((size_t)fmt >> 2) % SAY_SITES);
    struct say_site* s = 0;
    *more = 0;
    for (k = 0; k < SAY_SITES && !s; ++k, i = (i + 1) % SAY_SITES)
        if (g_site[i].fmt == fmt || !g_site[i].fmt)
            s = &g_site[i];
    if (!s)   /* the table is full */
        return 1;
    if (!s->fmt) {
        s->fmt = fmt;
        s->at = now;
        s->left = SAY_BURST;
    } else if (now - s->at >= 1000) {
        const long long add = (now - s->at) / 1000;
        s->left = add >= (long long)(SAY_BURST - s->left) ? SAY_BURST : s->left + (unsigned)add;
        s->at += add * 1000;
    }
    if (!s->left) {
        ++s->more;
        ++g_say_counted;
        return 0;
    }
    --s->left;
    *more = s->more;
    s->more = 0;
    return 1;
}

enum { SAY_LIMITED, SAY_ALWAYS, SAY_LAST };

static void say_line(int how, const char* fmt, va_list ap)
{
    struct timespec ts;
    unsigned more = 0;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    pthread_mutex_lock(&g_log);
    if (!g_log_over && (how != SAY_LIMITED || say_gate(fmt, ts.tv_sec * 1000LL + ts.tv_nsec / 1000000, &more))) {
        printf("%5ld.%03ld ", (long)ts.tv_sec % 100000, ts.tv_nsec / 1000000);
        vprintf(fmt, ap);
        if (more)
            printf(" (+%u more)", more);
        putchar('\n');
        if (how == SAY_LAST)
            g_log_over = 1;
    }
    pthread_mutex_unlock(&g_log);
}

void say(const char* fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    say_line(SAY_LIMITED, fmt, ap);
    va_end(ap);
}

void say_always(const char* fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    say_line(SAY_ALWAYS, fmt, ap);
    va_end(ap);
}

void say_last(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
void say_last(const char* fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    say_line(SAY_LAST, fmt, ap);
    va_end(ap);
}

void cp_step(int rank, const char* fmt, ...)
{
    static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;   /* the iAP2, AirPlay and screen threads */
    static int last;
    char text[160];
    FILE* f;
    va_list ap;
    pthread_mutex_lock(&lock);
    if (rank < last) {
        pthread_mutex_unlock(&lock);
        return;
    }
    last = rank;
    va_start(ap, fmt);
    vsnprintf(text, sizeof(text), fmt, ap);
    va_end(ap);
    say("step: %s", text);
    f = fopen(RAM3_STEP ".tmp", "w");
    if (f) {
        fprintf(f, "%s\n", text);
        fclose(f);
        rename(RAM3_STEP ".tmp", RAM3_STEP);
    }
    pthread_mutex_unlock(&lock);
}

void hexdump(const char* what, const void* p, unsigned n)
{
    const unsigned char* b = (const unsigned char*)p;
    unsigned i;
    pthread_mutex_lock(&g_log);
    if (!g_log_over) {
        printf("      %s (%u bytes):", what, n);
        for (i = 0; i < n; ++i)
            printf("%s%02x", i % 32 ? " " : "\n        ", b[i]);
        putchar('\n');
    }
    pthread_mutex_unlock(&g_log);
}
