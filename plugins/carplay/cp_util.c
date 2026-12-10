/* nbt_carplay: log, time, byte order, random numbers, small files.
 * SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Valentin Radu
 */
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include "mbedtls/ctr_drbg.h"
#include "mbedtls/entropy.h"
#include "cp.h"
#include "cp_clock.h"
#include "core/contract/ram3_screen.h"

static pthread_mutex_t g_log = PTHREAD_MUTEX_INITIALIZER;
static int g_log_over;   /* the summary line is out: nothing is printed after it */

/* The repeat limit (2026-12-08). Three lines on the NCM receive path (cp_ncm.c: overflow, bytes outside a block, block
 * length) and the failed audio write (cp_audio.c) are printed once per transfer or per 20 ms for as long as their
 * fault lasts, and the log is a file on the RAM disk. A call site is its format string (the pointer): it may print
 * SAY_BURST lines at once and then one a second; a line over that is counted, and the site's next printed line ends
 * with " (+N more)". The burst is there because many sites print several different lines within the same second (one
 * per USB interface, one per iAP2 message). A fixed table, no memory taken; a site that finds the table full is not
 * limited. Kept under g_log, which every line takes anyway: no further lock, and a counted line leaves it sooner than
 * a printed one. */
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
static unsigned long long g_say_counted;   /* lines counted instead of printed, the whole run */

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

static void say_last(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
static void say_last(const char* fmt, ...)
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

/* ---- the session's phase and result, the summary line (cp.h) ---- */

static const char* const PHASE_NAME[PH_N] = {
    [PH_START] = "START",
    [PH_ACP] = "ACP",
    [PH_USB_STACK] = "USB_STACK",
    [PH_USB_DEVICE] = "USB_DEVICE",
    [PH_USB_ATTACHED] = "USB_ATTACHED",
    [PH_CARPLAY_CONFIG] = "CARPLAY_CONFIG",
    [PH_USB_PIPES] = "USB_PIPES",
    [PH_NCM] = "NCM",
    [PH_MUX] = "MUX",
    [PH_PAIR_RECORD] = "PAIR_RECORD",
    [PH_TRUST_ASKED] = "TRUST_ASKED",
    [PH_PAIRED] = "PAIRED",
    [PH_LOCKDOWN] = "LOCKDOWN",
    [PH_CARKIT] = "CARKIT",
    [PH_IAP2_LINK] = "IAP2_LINK",
    [PH_IAP2_AUTH] = "IAP2_AUTH",
    [PH_IAP2_IDENT] = "IAP2_IDENT",
    [PH_CARPLAY_START] = "CARPLAY_START",
    [PH_AIRPLAY] = "AIRPLAY",
    [PH_AIRPLAY_VERIFIED] = "AIRPLAY_VERIFIED",
    [PH_AIRPLAY_SETUP] = "AIRPLAY_SETUP",
    [PH_VIDEO] = "VIDEO",
};

static const char* const RESULT_NAME[CP_R_N] = {
    [CP_R_UNKNOWN] = "UNKNOWN",
    [CP_R_USAGE] = "USAGE",
    [CP_R_NO_RANDOM] = "NO_RANDOM",
    [CP_R_ACP_FAIL] = "ACP_FAIL",
    [CP_R_NO_THREAD] = "NO_THREAD",
    [CP_R_USB_STACK] = "USB_STACK",
    [CP_R_NO_DEVICE] = "NO_DEVICE",
    [CP_R_USB_HELD] = "USB_HELD",
    [CP_R_USB_GONE] = "USB_GONE",
    [CP_R_USB_ATTACH] = "USB_ATTACH",
    [CP_R_NO_CARPLAY_CONFIG] = "NO_CARPLAY_CONFIG",
    [CP_R_USB_NOT_REPORTED] = "USB_NOT_REPORTED",
    [CP_R_MUX_MISSING] = "MUX_MISSING",
    [CP_R_NCM_DOWN] = "NCM_DOWN",
    [CP_R_AIRPLAY_NO_LISTEN] = "AIRPLAY_NO_LISTEN",
    [CP_R_MUX_NO_VERSION] = "MUX_NO_VERSION",
    [CP_R_MUX_READ_ERROR] = "MUX_READ_ERROR",
    [CP_R_MUX_BAD_DATA] = "MUX_BAD_DATA",
    [CP_R_TCP_NO_ANSWER] = "TCP_NO_ANSWER",
    [CP_R_TCP_REFUSED] = "TCP_REFUSED",
    [CP_R_LOCKDOWN_NO_ANSWER] = "LOCKDOWN_NO_ANSWER",
    [CP_R_LOCKDOWN_ERROR] = "LOCKDOWN_ERROR",
    [CP_R_PAIR_FAIL] = "PAIR_FAIL",
    [CP_R_PAIR_REFUSED] = "PAIR_REFUSED",
    [CP_R_TRUST_TIMEOUT] = "TRUST_TIMEOUT",
    [CP_R_TLS_FAIL] = "TLS_FAIL",
    [CP_R_CARKIT_NO_SERVICE] = "CARKIT_NO_SERVICE",
    [CP_R_IAP2_LINK_ENDED] = "IAP2_LINK_ENDED",
    [CP_R_IAP2_RESET] = "IAP2_RESET",
    [CP_R_IAP2_TIMEOUT] = "IAP2_TIMEOUT",
    [CP_R_IAP2_AUTH_FAIL] = "IAP2_AUTH_FAIL",
    [CP_R_IAP2_IDENT_REJECTED] = "IAP2_IDENT_REJECTED",
    [CP_R_UNPLUGGED] = "UNPLUGGED",
    [CP_R_STOPPED] = "STOPPED",
    [CP_R_STOP_AFTER] = "STOP_AFTER",
    [CP_R_PHONE_SILENT] = "PHONE_SILENT",
    [CP_R_AIRPLAY_OVER] = "AIRPLAY_OVER",
    [CP_R_AIRPLAY_NO_CONNECTION] = "AIRPLAY_NO_CONNECTION",
    [CP_R_RELAY_FAIL] = "RELAY_FAIL",
    [CP_R_RELAY_ENDED] = "RELAY_ENDED",
    [CP_R_IAP2_BT_FAIL] = "IAP2_BT_FAIL",
    [CP_R_RANDOM_FAILED] = "RANDOM_FAILED",
    [CP_R_MUX_WRITE_ERROR] = "MUX_WRITE_ERROR",
};

const char* cp_result_name(int result)
{
    return result > 0 && result < CP_R_N && RESULT_NAME[result] ? RESULT_NAME[result] : "UNKNOWN";
}

const char* cp_phase_name(int phase)
{
    return phase >= 0 && phase < PH_N && PHASE_NAME[phase] ? PHASE_NAME[phase] : "?";
}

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
    /* A look and a store, no lock (the signal handler calls this): when two threads, or one and the signal handler,
     * note a reason at the very same moment, either of the two may stay. Both are then true reasons of the same end.
     * (A compare-and-swap in one step is not there for the processor this is built for: i386, GCC 4.4.) */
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

long long ms_now(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1000LL + ts.tv_nsec / 1000000;
}

/* cp_clock.h: a condition variable on CLOCK_MONOTONIC, and its deadlines */
void cond_init_mono(pthread_cond_t* c)
{
    pthread_condattr_t a;
    pthread_condattr_init(&a);
    pthread_condattr_setclock(&a, CLOCK_MONOTONIC);
    pthread_cond_init(c, &a);
    pthread_condattr_destroy(&a);
}

void deadline_mono(struct timespec* t, unsigned ms)
{
    clock_gettime(CLOCK_MONOTONIC, t);
    t->tv_sec += ms / 1000;
    t->tv_nsec += (long)(ms % 1000) * 1000000L;
    if (t->tv_nsec >= 1000000000L) {
        t->tv_nsec -= 1000000000L;
        ++t->tv_sec;
    }
}

void sleep_ms(unsigned ms)
{
    struct timespec t;
    t.tv_sec = ms / 1000;
    t.tv_nsec = (long)(ms % 1000) * 1000000L;
    while (nanosleep(&t, &t) && errno == EINTR) {
    }
}

void put16(unsigned char* p, unsigned v)
{
    p[0] = (unsigned char)(v >> 8);
    p[1] = (unsigned char)v;
}

void put32(unsigned char* p, unsigned v)
{
    p[0] = (unsigned char)(v >> 24);
    p[1] = (unsigned char)(v >> 16);
    p[2] = (unsigned char)(v >> 8);
    p[3] = (unsigned char)v;
}

unsigned get16(const unsigned char* p)
{
    return (unsigned)p[0] << 8 | p[1];
}

unsigned get32(const unsigned char* p)
{
    return (unsigned)p[0] << 24 | (unsigned)p[1] << 16 | (unsigned)p[2] << 8 | p[3];
}

void put16le(unsigned char* p, unsigned v)
{
    p[0] = (unsigned char)v;
    p[1] = (unsigned char)(v >> 8);
}

void put32le(unsigned char* p, unsigned v)
{
    put16le(p, v & 0xffff);
    put16le(p + 2, v >> 16);
}

void put64le(unsigned char* p, unsigned long long v)
{
    put32le(p, (unsigned)v);
    put32le(p + 4, (unsigned)(v >> 32));
}

unsigned get16le(const unsigned char* p)
{
    return (unsigned)p[1] << 8 | p[0];
}

unsigned get32le(const unsigned char* p)
{
    return get16le(p + 2) << 16 | get16le(p);
}

void tohex(char* out, const unsigned char* b, unsigned n)
{
    static const char d[] = "0123456789abcdef";
    unsigned i;
    for (i = 0; i < n; ++i) {
        out[2 * i] = d[b[i] >> 4];
        out[2 * i + 1] = d[b[i] & 15];
    }
    out[2 * n] = 0;
}

/* ---- random numbers: Mbed TLS CTR-DRBG, shared by every thread ---- */

static mbedtls_entropy_context g_entropy;
static mbedtls_ctr_drbg_context g_drbg;
static pthread_mutex_t g_rng = PTHREAD_MUTEX_INITIALIZER;

int cp_random_init(void)
{
    mbedtls_entropy_init(&g_entropy);
    mbedtls_ctr_drbg_init(&g_drbg);
    return mbedtls_ctr_drbg_seed(&g_drbg, mbedtls_entropy_func, &g_entropy, (const unsigned char*)"nbt-carplay", 11)
               ? -1
               : 0;
}

int cp_rng(void* ctx, unsigned char* out, size_t n)
{
    int r;
    (void)ctx;
    pthread_mutex_lock(&g_rng);
    r = 0;
    while (n && !r) {   /* the DRBG gives at most MBEDTLS_CTR_DRBG_MAX_REQUEST bytes per call */
        const size_t k = n > 1024 ? 1024 : n;
        r = mbedtls_ctr_drbg_random(&g_drbg, out, k);
        out += k;
        n -= k;
    }
    pthread_mutex_unlock(&g_rng);
    return r;
}

void cp_random(void* out, size_t n)
{
    if (cp_rng(0, (unsigned char*)out, n)) {
        say("random: the generator failed");
        cp_summary(CP_R_RANDOM_FAILED, -1);   /* the log's last line also on this end */
        abort();
    }
}

unsigned cp_rand32(void)
{
    unsigned v;
    cp_random(&v, sizeof(v));
    return v;
}

/* ---- files ---- */

int file_read(const char* path, void* buf, unsigned size)
{
    FILE* f = fopen(path, "rb");
    size_t n;
    if (!f)
        return -1;
    n = fread(buf, 1, size, f);
    fclose(f);
    return (int)n;
}

int file_write(const char* path, const void* data, unsigned n)
{
    char tmp[300];
    FILE* f;
    snprintf(tmp, sizeof(tmp), "%s.tmp", path);
    f = fopen(tmp, "wb");
    if (!f)
        return -1;
    if (fwrite(data, 1, n, f) != n) {
        fclose(f);
        unlink(tmp);
        return -1;
    }
    if (fclose(f) || rename(tmp, path)) {
        unlink(tmp);
        return -1;
    }
    return 0;
}

static void state_path(char* out, unsigned size, const char* name)
{
    snprintf(out, size, "%s/%s", g_opt.state_dir, name);
}

int state_read(const char* name, void* buf, unsigned size)
{
    char p[300];
    state_path(p, sizeof(p), name);
    return file_read(p, buf, size);
}

int state_write(const char* name, const void* data, unsigned n)
{
    char p[300];
    mkdir(g_opt.state_dir, 0700);
    state_path(p, sizeof(p), name);
    if (file_write(p, data, n)) {
        say("state: %s could not be written", p);
        return -1;
    }
    chmod(p, 0600);
    return 0;
}

void flag_set(const char* path, const char* text)
{
    FILE* f = fopen(path, "w");
    if (!f)
        return;
    if (text)
        fputs(text, f);
    fclose(f);
    chmod(path, 0644);
}

void flag_clear(const char* path)
{
    unlink(path);
}
