/* SPDX-License-Identifier: GPL-3.0-only
 * nbt_carplay: the CarPlay-only call mode ("Maintain Bluetooth" unticked in iDrive). */

/* Copyright (C) 2026 Valentin Radu */
#include <math.h>
#include <pthread.h>
#include <sched.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include "plugins/carplay/carplay.h"
#include "plugins/carplay/calls/a2i/a2i.h"
#include "plugins/carplay/calls/callplan/callplan.h"
#include "plugins/carplay/calls/calls.h"
#include "core/contract/ram3_audio.h"
#include "core/contract/ram3_phone.h"
#include "core/contract/ram3_screen.h"

#define MODE_FILE RAM3_CP_BT_MODE
#define NAD16_FILE "/var/opt/hmi/data/rw/NbtAndroidAutoRT/nad-16k"
#define TEL_WANT RAM3_CP_TEL_WANT
#define TEL_HAVE RAM3_CP_TEL_HAVE
#define TEL_FOREIGN RAM3_CP_TEL_FOREIGN   /* nbt_knob: a telephone connection of someone else (its id) */

static int g_mode;
static unsigned g_nad_rate = 8000;

void tel_init(void)
{
    char b[8];
    const int n = file_read(MODE_FILE, b, sizeof(b) - 1);
    const char* e = getenv("NBT_NAD_16K");
    if (n > 0) {
        b[n] = 0;
        g_mode = !strncmp(b, "off", 3);
    }
    if (g_mode && getenv("NBT_CP_TEL") && !strcmp(getenv("NBT_CP_TEL"), "0")) {
        /* the kill switch: Maintain Bluetooth off behaves as on (without the shim, which boot.sh did not link) */
        g_mode = 0;
        say("tel: Maintain Bluetooth off, but NBT_CP_TEL=0: the CarPlay-only call mode is switched off");
    }
    if ((e && !strcmp(e, "1")) || access(NAD16_FILE, F_OK) == 0)
        g_nad_rate = 16000;
    if (g_mode)
        say("tel: Maintain Bluetooth off: CarPlay-only calls, the NAD links at %u Hz; telephony offered %s", g_nad_rate,
            g_opt.wireless ? "as Opus (wireless), resampled" : "at that rate (wired)");
}

int tel_mode(void)
{
    return g_mode;
}

unsigned tel_nad_rate(void)
{
    return g_nad_rate;
}

static pthread_mutex_t g_m = PTHREAD_MUTEX_INITIALIZER;   /* g_plan, g_pending */
static struct callplan g_plan;
static int g_pending;            /* actions not carried out yet */
static int g_on;                 /* the runtime runs (the mode, wired) */
static volatile int g_quit;
static pthread_t g_worker;
static struct a2i g_a2i;

static uint32_t now32(void)
{
    return (uint32_t)ms_now();
}

static void add(int actions, const char* why)
{
    if (actions)
        say("tel: %s -> actions 0x%02x (%s)", why, actions, callplan_phase_name(g_plan.phase));
    g_pending |= actions;
}

void tel_call_state(int status, int direction, const unsigned char* uuid, unsigned uuid_n)
{
    uint32_t h = 0;
    unsigned i;
    if (!g_on)
        return;
    if (uuid && uuid_n) {   /* FNV-1a of the CallUUID: tells a second call from the first */
        h = 2166136261u;
        for (i = 0; i < uuid_n; ++i)
            h = (h ^ uuid[i]) * 16777619u;
        if (!h)
            h = 1;
    }
    pthread_mutex_lock(&g_m);
    add(callplan_state(&g_plan, status, direction, h, now32()), "call state");
    pthread_mutex_unlock(&g_m);
}

void tel_stream(const char* audio_type, int open)
{
    if (!g_on || !audio_type || strcmp(audio_type, "telephony"))
        return;
    pthread_mutex_lock(&g_m);
    add(callplan_telephony(&g_plan, open, now32()), open ? "telephony stream open" : "telephony stream closed");
    pthread_mutex_unlock(&g_m);
}

int tel_route(const char* audio_type)
{
    int r = CP_ROUTE_MIX;
    if (!g_on || !audio_type)
        return r;
    pthread_mutex_lock(&g_m);
    if (!strcmp(audio_type, "alert"))
        r = callplan_alert_route(&g_plan);
    else if (!strcmp(audio_type, "telephony"))
        r = callplan_telephony_route(&g_plan);
    pthread_mutex_unlock(&g_m);
    return r;
}

int tel_mic_held(void)   /* MIC_HOLD .. MIC_FREE: the plan is not idle */
{
    int r;
    if (!g_on)
        return 0;
    pthread_mutex_lock(&g_m);
    r = callplan_mic_held(&g_plan);
    pthread_mutex_unlock(&g_m);
    return r;
}

/* our microphone is down: our capture closed and Siri's scenario gone (nbt_knob removes it with the want file) */
static int tel_mic_down(void)
{
    return !mic_capture_open() && access(RAM3_CP_SIRI_MIC_OK, F_OK) != 0;
}

static char g_want[16];
static unsigned long g_want_n;
static unsigned long g_want_first;   /* the counter this want began with: older answers are not for it */
static long long g_want_at;

static void want(const char* what)   /* worker thread; "" = nothing */
{
    char b[48];
    if (!strcmp(what, g_want) && ms_now() - g_want_at < 1000)
        return;
    if (strcmp(what, g_want))
        g_want_first = g_want_n + 1;
    snprintf(g_want, sizeof(g_want), "%s", what);
    g_want_at = ms_now();
    if (!what[0]) {
        flag_clear(TEL_WANT);
        return;
    }
    snprintf(b, sizeof(b), "%s %lu\n", what, ++g_want_n);
    flag_set(TEL_WANT, b);
}

/* nbt_knob's answer for `what`: 1 ok, -1 failed (or blocked), 0 not yet. Each answer carries the counter of the
 * want it answers: one to an earlier want (a "call ok" left from the last call) is not taken. */
static int have(const char* what)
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
static int wait_have(const char* what, unsigned ms, int abort_on)
{
    const long long t0 = ms_now();
    while (!g_quit) {
        int r, ab;
        want(what);
        r = have(what);
        if (r)
            return r;
        pthread_mutex_lock(&g_m);
        ab = g_pending & abort_on;
        pthread_mutex_unlock(&g_m);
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

#define RING_RATE 44100u
#define RING_Q (RING_RATE * 2u)            /* 2 s of the ringtone, mono */
#define RING_PREBUF (RING_RATE * 60u / 1000u)   /* 60 ms reserve before starting playback */
#define RING_MAX_Q RING_RATE               /* 1 s hysteresis cap (absorbs 093 setup latency without stale lag) */
#define RING_CUT_TO (RING_RATE / 4u)       /* trim back to 250 ms in one smooth crossfaded step */

static struct {
    pthread_mutex_t m;
    short* q;
    unsigned rd, n;
    int waiting, cut;
    int prev;
    unsigned pos;                /* resampling: next output position in [0, RING_RATE) between prev and cur */
    double fade, last, tail;     /* 4 ms click-free fade-in / crossfade / smooth decay on underrun */
    void* h;
    pthread_t t;
    int t_on;
    volatile int stop, dead;
    unsigned long long frames, dry, fails;
} g_ring = {PTHREAD_MUTEX_INITIALIZER, 0, 0, 0, 1, 0, 0, 0, 0.0, 0.0, 0.0, 0, 0, 0, 0, 0, 0, 0, 0};

/* the ringtone (S16 interleaved, `channels`, `rate`) into the ring queue at 44100 mono */
void tel_ring_pcm(const short* pcm, unsigned frames, unsigned channels, unsigned rate)
{
    unsigned f;
    if (!g_on || !channels || rate < 8000 || !g_ring.q)
        return;
    pthread_mutex_lock(&g_ring.m);
    for (f = 0; f < frames; ++f) {
        const short* s = pcm + f * channels;
        const int cur = channels > 1 ? (s[0] + s[1]) / 2 : s[0];
        while (g_ring.pos < RING_RATE) {
            const int v = g_ring.prev + (int)((long long)(cur - g_ring.prev) * g_ring.pos / RING_RATE);
            if (g_ring.n == RING_Q) {   /* full: the oldest goes */
                g_ring.rd = (g_ring.rd + 1) % RING_Q;
                --g_ring.n;
            }
            g_ring.q[(g_ring.rd + g_ring.n) % RING_Q] = (short)v;
            ++g_ring.n;
            g_ring.pos += rate;
        }
        g_ring.pos -= RING_RATE;
        g_ring.prev = cur;
    }
    if (g_ring.n > RING_MAX_Q) {
        const unsigned drop = g_ring.n - RING_CUT_TO;
        g_ring.rd = (g_ring.rd + drop) % RING_Q;
        g_ring.n -= drop;
        g_ring.cut = 1;
    }
    pthread_mutex_unlock(&g_ring.m);
}

/* the ring stream: like audio/audio.c's outputs (3 x 4096 bytes, the legacy cookie: it starts on the second write);
 * channel 1 silent, channel 2 the ringtone (silence while none is queued) */
static void* ring_thread(void* arg)
{
    const long long package_ms = 4096 / 4 * 1000 / RING_RATE;
    long long last = 0;
    unsigned primed = 0, fails = 0;
    struct sched_param sp;
    int policy;
    (void)arg;
    if (pthread_getschedparam(pthread_self(), &policy, &sp) == 0) {
        sp.sched_priority = 21;   /* match audio/audio.c A2I writer priority */
        pthread_setschedparam(pthread_self(), SCHED_RR, &sp);
    }
    while (!g_ring.stop) {
        void* b = 0;
        size_t size = 0;
        unsigned i, frames;
        short* o;
        int r;
        if (primed >= 2) {
            const long long due = last + package_ms - 2, now = ms_now();
            if (due - now > 1) {
                sleep_ms((unsigned)(due - now));
                continue;
            }
            if (g_a2i.notification(g_ring.h) != 0) {
                sleep_ms(1);
                continue;
            }
        }
        r = g_a2i.buffer(g_ring.h, &b, &size);
        if (r || !b || !size) {
            sleep_ms(2);
            continue;
        }
        o = (short*)b;
        frames = (unsigned)(size / 4);
        pthread_mutex_lock(&g_ring.m);
        for (i = 0; i < frames; ++i) {
            int have = 0, s = 0;
            o[2 * i] = 0;
            if (g_ring.waiting) {
                if (g_ring.n >= RING_PREBUF)
                    g_ring.waiting = 0;
            }
            if (!g_ring.waiting) {
                if (g_ring.n) {
                    s = g_ring.q[g_ring.rd];
                    g_ring.rd = (g_ring.rd + 1) % RING_Q;
                    --g_ring.n;
                    have = 1;
                } else {
                    g_ring.waiting = 1;
                    ++g_ring.dry;
                }
            }
            if (have) {
                if (g_ring.cut) {
                    g_ring.cut = 0;
                    g_ring.fade = 0.0;
                    g_ring.tail = g_ring.last;
                }
                if (g_ring.fade < 1.0) {
                    g_ring.fade += 1.0 / 176.0;   /* ~4 ms fade-in / crossfade at 44.1 kHz */
                    if (g_ring.fade > 1.0)
                        g_ring.fade = 1.0;
                }
                g_ring.last = (double)s * g_ring.fade + g_ring.tail * (1.0 - g_ring.fade);
            } else {
                g_ring.fade = 0.0;
                g_ring.last *= 0.985;
                if (fabs(g_ring.last) < 1.0)
                    g_ring.last = 0.0;
                g_ring.tail = g_ring.last;
            }
            o[2 * i + 1] = (short)(g_ring.last >= 0.0 ? g_ring.last + 0.5 : g_ring.last - 0.5);
        }
        g_ring.frames += frames;
        pthread_mutex_unlock(&g_ring.m);
        if (g_a2i.write(g_ring.h, b, size, 0)) {
            ++g_ring.fails;
            if (++fails >= 50) {
                say("tel: ring: 50 writes failed in a row: the ring stream is dead");
                g_ring.dead = 1;
                break;
            }
            sleep_ms(20);
            continue;
        }
        fails = 0;
        ++primed;
        last = ms_now();
    }
    return 0;
}

static void ring_close(void)
{
    if (g_ring.t_on) {
        g_ring.stop = 1;
        pthread_join(g_ring.t, 0);
        g_ring.t_on = 0;
    }
    if (g_ring.h) {
        g_a2i.close(&g_ring.h);
        g_ring.h = 0;
        say("tel: ring: /input_stereo_4 closed (%llu frames, %llu without ringtone, %llu failed writes)",
            g_ring.frames, g_ring.dry, g_ring.fails);
    }
}

/* -1 failed, 0 aborted, 1 up */
static int ring_up(void)
{
    struct a2i_config c;
    const long long t0 = ms_now();
    int r;
    memset(&c, 0, sizeof(c));
    c.magic = 0x02000000;
    c.direction = 0;
    c.one = 1;
    c.buffers = 3;
    c.buffer_bytes = 4096;
    c.channels = 2;
    c.bytes_per_sample = 2;
    c.rate = RING_RATE;
    c.endpoint = "input_stereo_4";
    c.interleaved = 1;
    c.cookie = 0x05555555;
    c.timeout_ms = 1500;
    pthread_mutex_lock(&g_ring.m);
    g_ring.rd = g_ring.n = g_ring.pos = 0;
    g_ring.waiting = 1;
    g_ring.cut = 0;
    g_ring.prev = 0;
    g_ring.fade = g_ring.last = g_ring.tail = 0.0;
    g_ring.frames = g_ring.dry = g_ring.fails = 0;
    pthread_mutex_unlock(&g_ring.m);
    g_ring.h = 0;
    g_ring.stop = g_ring.dead = 0;
    r = g_a2i.open(&g_ring.h, &c);
    if (r || !g_ring.h) {
        say("tel: ring: /input_stereo_4 not opened (%d %s)", r, g_a2i.error ? g_a2i.error(r) : "");
        g_ring.h = 0;
        return -1;
    }
    g_ring.t_on = !pthread_create(&g_ring.t, 0, ring_thread, 0);
    if (!g_ring.t_on) {
        ring_close();
        return -1;
    }
    say("tel: ring: /input_stereo_4 open (first), asking nbt_knob for the focus (0x80, 0x01)");
    r = wait_have("ring", 7000, CPA_RING_DOWN);
    if (r > 0)
        say("tel: ring: up (connection 093) %lld ms after the ringing", ms_now() - t0);
    return r;
}

static void ring_down(void)
{
    ring_close();
    if (!strcmp(g_want, "ring"))
        want("");
}

#define CALL_FRAME 64u        /* samples per write (128 bytes) */
#define CALL_JB_MS 500u
#define CALL_JB_START_MS 60u
#define CALL_JB_TRIM_MS 200u
/* wireless (Wi-Fi to the bridge board, then the iPhone): its packets come less evenly than over the cable */
#define CALL_JB_START_W_MS 100u
#define CALL_JB_TRIM_W_MS 300u
#define UPLINK_N 16384u       /* natp's uplink for the iPhone's microphone: 2 s at 8 kHz */

static struct {
    pthread_mutex_t m;
    short* jb;                /* the jitter buffer, CALL_JB_MS at the NAD rate */
    unsigned cap, rd, n, start, trim;
    int playing;              /* taking from it (else filling up) */
    int prev;
    unsigned pos;
    long acc;                 /* the samples summed since the last one out (rate well above the NAD rate) */
    unsigned accn;
    unsigned long long gaps, trims, dropped;
    void *out, *in;           /* /input_mono_3, /output_mono_3 */
    pthread_t wt, ct;
    int wt_on, ct_on, primed;
    volatile int stop, dead;
    unsigned long long written, fails, captured;
    volatile long long focus_at;
    short uplink[UPLINK_N];
    volatile uint32_t up_w;   /* uplink samples written so far */
    volatile long long up_at; /* when the last ones came */
} g_call;   /* its mutex is made by tel_start, before anything uses it */

static void jb_put(int v)   /* g_call.m held */
{
    if (g_call.n == g_call.cap) {
        g_call.rd = (g_call.rd + 1) % g_call.cap;
        --g_call.n;
        ++g_call.dropped;
    }
    g_call.jb[(g_call.rd + g_call.n) % g_call.cap] = (short)v;
    ++g_call.n;
}

void tel_call_pcm(const short* pcm, unsigned frames, unsigned channels, unsigned rate)
{
    unsigned f;
    if (!g_on || !channels || rate < 8000 || !g_call.jb)
        return;
    pthread_mutex_lock(&g_call.m);
    for (f = 0; f < frames; ++f) {
        const short* s = pcm + f * channels;
        const int cur = channels > 1 ? (s[0] + s[1]) / 2 : s[0];
        if (rate >= 2 * g_nad_rate) {
            g_call.acc += cur;
            ++g_call.accn;
            g_call.pos += g_nad_rate;
            if (g_call.pos >= rate) {
                g_call.pos -= rate;
                jb_put((int)(g_call.acc / (long)g_call.accn));
                g_call.acc = 0;
                g_call.accn = 0;
            }
            continue;
        }
        while (g_call.pos < g_nad_rate) {
            jb_put(g_call.prev + (int)((long long)(cur - g_call.prev) * g_call.pos / g_nad_rate));
            g_call.pos += rate;
        }
        g_call.pos -= g_nad_rate;
        g_call.prev = cur;
    }
    pthread_mutex_unlock(&g_call.m);
}

/* one frame of the far end out of the jitter buffer */
static void jb_take(short* o, unsigned k)
{
    unsigned i = 0;
    pthread_mutex_lock(&g_call.m);
    if (!g_call.playing && g_call.n >= g_call.start)
        g_call.playing = 1;
    if (g_call.playing && g_call.n > g_call.trim) {   /* the clocks drifted apart: back to the start level */
        const unsigned drop = g_call.n - g_call.start;
        g_call.rd = (g_call.rd + drop) % g_call.cap;
        g_call.n -= drop;
        ++g_call.trims;
    }
    if (g_call.playing)
        for (; i < k && g_call.n; ++i) {
            o[i] = g_call.jb[g_call.rd];
            g_call.rd = (g_call.rd + 1) % g_call.cap;
            --g_call.n;
        }
    if (g_call.playing && i < k) {   /* a gap: silence, then fill up again */
        g_call.playing = 0;
        ++g_call.gaps;
    }
    pthread_mutex_unlock(&g_call.m);
    for (; i < k; ++i)
        o[i] = 0;
}

static int g_call_err_step, g_call_err_rc;   /* the last failure: 1 GetNotification, 2 GetBuffer, 3 Out_Write */
#define A2I_ERR_TIMEOUT 21
#define A2I_ERR_STOPPED 22
static int call_write_one(void)   /* 0 written, -1 failed */
{
    void* b = 0;
    size_t size = 0;
    int rc = g_a2i.buffer(g_call.out, &b, &size);
    if (rc || !b || !size) {
        g_call_err_step = 2;
        g_call_err_rc = rc;
        return -1;
    }
    jb_take((short*)b, (unsigned)(size / 2));
    rc = g_a2i.write(g_call.out, b, size, 0);
    if (rc) {
        g_call_err_step = 3;
        g_call_err_rc = rc;
        return -1;
    }
    ++g_call.written;
    return 0;
}

/* diagnostics: the first failure's step and code, and when the writes are taken again, in ms from 090 */
static void call_fail_log(unsigned fails)
{
    static const char* const steps[] = {"?", "GetNotification", "GetBuffer", "Out_Write"};
    const long long up = g_call.focus_at;
    say("tel: call: /input_mono_3 write failing (%s %d %s), %s", steps[g_call_err_step & 3], g_call_err_rc,
        g_a2i.error ? g_a2i.error(g_call_err_rc) : "", up ? "after 090" : "before 090");
    (void)fails;
}

static int call_may_die(void);

static void* call_writer(void* arg)
{
    const long long frame_us = (long long)CALL_FRAME * 1000000 / g_nad_rate;
    long long t0 = 0, k = 0;
    unsigned fails = 0, streaks = 0, restarts = 0;   /* streaks: failure runs logged (5 per call) */
    (void)arg;
    {   /* priming: 4 + 10 frames as fast as they are taken (within 1 s) */
        const long long until = ms_now() + 1000;
        unsigned done = 0;
        while (!g_call.stop && done < 14 && ms_now() < until) {
            if (call_write_one()) {
                sleep_ms(1);
                continue;
            }
            ++done;
        }
        if (done < 14) {
            say("tel: call: /input_mono_3 took only %u of 14 priming frames: dead", done);
            g_call.dead = 1;
            return 0;
        }
        g_call.primed = 1;
    }
    while (!g_call.stop) {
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
        int nrc = g_a2i.notification(g_call.out);
        if (nrc) {
            g_call_err_step = 1;
            g_call_err_rc = nrc;
            if (nrc == A2I_ERR_STOPPED) {   /* the transfer stopped: Start again (as after the first "no buffer") */
                const int src = g_a2i.start(g_call.out);
                if (restarts++ < 5)
                    say("tel: call: /input_mono_3 stopped: started again (%d)", src);
            }
        }
        if (nrc != 0 || call_write_one()) {
            if (!fails && streaks < 5)
                call_fail_log(fails);
            ++g_call.fails;
            if (++fails >= 50 && call_may_die()) {
                say("tel: call: 50 writes failed in a row: /input_mono_3 is dead");
                g_call.dead = 1;
                break;
            }
        } else {
            if (fails && streaks++ < 5) {
                const long long up = g_call.focus_at;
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
    const long long up = g_call.focus_at;
    return up && ms_now() - up >= CALL_DEAD_AFTER_UP_MS;
}
static void* call_capture(void* arg)
{
    const long long t0 = ms_now();
    unsigned timeouts = 0;
    (void)arg;
    while (!g_call.stop) {
        void* b = 0;
        size_t size = 0;
        const short* s;
        unsigned i, k;
        uint32_t w;
        const int nrc = g_a2i.notification(g_call.in);
        if (nrc != 0) {
            if (timeouts < 3 || nrc != A2I_ERR_TIMEOUT)
                say("tel: call: /output_mono_3 GetNotification %d %s (%s, %llu samples)", nrc,
                    g_a2i.error ? g_a2i.error(nrc) : "", g_call.focus_at ? "after 090" : "before 090", g_call.captured);
            if (nrc == A2I_ERR_TIMEOUT && !call_may_die() && ms_now() - t0 < CALL_UP_START_MS + 8000) {
                ++timeouts;
                continue;
            }
            if (nrc == A2I_ERR_TIMEOUT && g_call.captured && ms_now() - g_call.up_at < 1000) {
                ++timeouts;
                continue;
            }
            say("tel: call: /output_mono_3 GetNotification failed after %llu samples (%u timeouts): dead",
                g_call.captured, timeouts);
            g_call.dead = 1;
            break;
        }
        if (g_a2i.buffer(g_call.in, &b, &size) || !b || !size)
            continue;
        s = (const short*)b;
        k = (unsigned)(size / 2);
        w = g_call.up_w;
        for (i = 0; i < k; ++i)
            g_call.uplink[(w + i) % UPLINK_N] = s[i];
        __asm__ __volatile__("" ::: "memory");
        g_call.up_w = w + k;
        g_call.up_at = ms_now();
        if (!g_call.captured)
            say("tel: call: natp's uplink comes (/output_mono_3, %u samples per buffer, %lld ms, %u timeouts before, "
                "%lld ms after 090)", k, ms_now() - t0, timeouts, g_call.focus_at ? ms_now() - g_call.focus_at : -1LL);
        g_call.captured += k;
    }
    return 0;
}

/* the iPhone's microphone during the call (audio/mic.c): natp's uplink since *pos, at most max samples; the rate in
 * *rate; 0 = nothing new (-1: no uplink running) */
int tel_uplink_read(unsigned* pos, short* out, unsigned max, unsigned* rate)
{
    uint32_t w;
    unsigned k = 0;
    if (!g_on || !g_call.ct_on)
        return -1;
    w = g_call.up_w;
    if ((int)(w - *pos) < 0 || w - *pos > UPLINK_N / 2)
        *pos = w;   /* new, or too far behind */
    while (k < max && *pos != w)
        out[k++] = g_call.uplink[(*pos)++ % UPLINK_N];
    *rate = g_nad_rate;
    return (int)k;
}

static void call_close(void)
{
    g_call.stop = 1;
    if (g_call.ct_on)   /* the capture thread may have opened /output_mono_3 again (call_capture) */
        pthread_join(g_call.ct, 0);
    g_call.ct_on = 0;
    if (g_call.in) {   /* /output_mono_3 first: an eCall / telematics call needs that bus */
        g_a2i.stop(g_call.in);
        g_a2i.close(&g_call.in);
        g_call.in = 0;
        say("tel: call: /output_mono_3 closed (%llu samples of natp's uplink)", g_call.captured);
    }
    if (g_call.wt_on) {
        pthread_join(g_call.wt, 0);
        g_call.wt_on = 0;
    }
    if (g_call.out) {
        g_a2i.stop(g_call.out);
        g_a2i.close(&g_call.out);
        g_call.out = 0;
        say("tel: call: /input_mono_3 closed (%llu frames, %llu failed; jitter buffer: %llu gaps, %llu trims, "
            "%llu samples dropped)", g_call.written, g_call.fails, g_call.gaps, g_call.trims, g_call.dropped);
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
    c.rate = g_nad_rate;
    c.endpoint = endpoint;
    c.interleaved = 0;
    c.cookie = 0x0ABABABA;
    c.timeout_ms = 150;
    *h = 0;
    r = g_a2i.open(h, &c);
    if (r || !*h) {
        say("tel: call: %s not opened (%d %s)", endpoint, r, g_a2i.error ? g_a2i.error(r) : "");
        *h = 0;
        return -1;
    }
    return 0;
}

/* -1 failed, 0 aborted, 1 up */
static int call_up(void)
{
    const long long t0 = ms_now();
    int r;
    void* b = 0;
    size_t size = 0;
    pthread_mutex_lock(&g_call.m);
    g_call.rd = g_call.n = g_call.pos = g_call.accn = 0;
    g_call.prev = g_call.playing = 0;
    g_call.acc = 0;
    g_call.gaps = g_call.trims = g_call.dropped = 0;
    pthread_mutex_unlock(&g_call.m);
    g_call.stop = g_call.dead = g_call.primed = 0;
    g_call.focus_at = 0;
    g_call.written = g_call.fails = g_call.captured = 0;
    say("tel: call: asking nbt_knob for natp's scenario AmxHandsfree_NAD");
    r = wait_have("scenario", 6000, CPA_CALL_DOWN);
    if (r <= 0)
        return r;
    if (nad_open(&g_call.in, "/output_mono_3", 1) || g_a2i.start(g_call.in))
        return -1;
    g_call.ct_on = !pthread_create(&g_call.ct, 0, call_capture, 0);
    if (!g_call.ct_on)
        return -1;
    if (nad_open(&g_call.out, "/input_mono_3", 0))
        return -1;
    if (g_a2i.buffer(g_call.out, &b, &size) || !b || !size)   /* "no buffer" before the start */
        g_a2i.start(g_call.out);
    else {   /* a buffer already: the first frame */
        jb_take((short*)b, (unsigned)(size / 2));
        g_a2i.write(g_call.out, b, size, 0);
    }
    g_call.wt_on = !pthread_create(&g_call.wt, 0, call_writer, 0);
    if (!g_call.wt_on)
        return -1;
    while (!g_call.primed && !g_call.dead && ms_now() - t0 < 8000)
        sleep_ms(5);
    if (!g_call.primed)
        return -1;
    say("tel: call: the NAD links run (%u Hz), asking nbt_knob for the focus (0x15, 0x01)", g_nad_rate);
    r = wait_have("call", 7000, CPA_CALL_DOWN);
    if (r <= 0)
        return r;
    g_call.focus_at = ms_now();
    say("tel: call: up (connection 090) %lld ms after the telephony stream (%llu writes failed before)", ms_now() - t0,
        g_call.fails);
    return 1;
}

static void call_down(void)
{
    call_close();
    if (!strcmp(g_want, "scenario") || !strcmp(g_want, "call"))
        want("");
}

/* the controller's TEL key, or the PHONE key without a call (nbt_knob writes TEL_UI): CarPlay's Phone app instead of
 * iDrive's Telephone menu, which has no phone in this mode */
#define TEL_UI RAM3_CP_UI
#define TEL_URL_FILE "/var/opt/hmi/data/rw/NbtAndroidAutoRT/carplay.tel-url"
static void ui_if_asked(void)
{
    char url[96] = "mobilephone:";
    char b[96];
    int n;
    if (access(TEL_UI, F_OK) != 0)
        return;
    unlink(TEL_UI);
    n = file_read(TEL_URL_FILE, b, sizeof(b) - 1);
    if (n > 0) {
        b[n] = 0;
        b[strcspn(b, "\r\n")] = 0;
        if (b[0])
            snprintf(url, sizeof(url), "%s", b);
    }
    if (!airplay_connected()) {
        say("tel: Phone app asked, but no CarPlay session");
        return;
    }
    airplay_request_ui(url);
    say("tel: TEL / PHONE key: the iPhone asked for %s (requestUI; CAR-INPUT tel-key-url)", url);
}

static void* worker(void* arg)
{
    long long next_refresh = 0;
    (void)arg;
    int foreign = 0;
    while (!g_quit) {
        int a;
        const int f = access(TEL_FOREIGN, F_OK) == 0;
        pthread_mutex_lock(&g_m);
        if (f != foreign) {   /* the foreign guard: everything down at once, nothing up while it lasts */
            foreign = f;
            add(callplan_foreign(&g_plan, f), f ? "a foreign telephone connection" : "the foreign connection gone");
        }
        add(callplan_tick(&g_plan, tel_mic_down(), now32()), "tick");
        a = g_pending;
        g_pending = 0;
        pthread_mutex_unlock(&g_m);
        if (g_call.dead && (g_call.out || g_call.in)) {   /* a NAD link died while up */
            g_call.dead = 0;
            pthread_mutex_lock(&g_m);
            add(callplan_failed(&g_plan, CP_PATH_CALL), "a NAD link is dead");
            a |= g_pending;
            g_pending = 0;
            pthread_mutex_unlock(&g_m);
        }
        if (g_ring.dead && g_ring.h) {   /* the ring stream died while up */
            g_ring.dead = 0;
            pthread_mutex_lock(&g_m);
            add(callplan_failed(&g_plan, CP_PATH_RING), "ring stream dead");
            a |= g_pending;
            g_pending = 0;
            pthread_mutex_unlock(&g_m);
        }
        if (a & CPA_SHOW) {   /* ringing: CarPlay on screen if it is hidden (the plugin's show request, no key to iDrive) */
            if (access(RAM3_HIDDEN, F_OK) == 0) {
                /* "call": the plugin goes back to the screen it came from once the call is over, unless the driver
                 * chose another one meanwhile */
                flag_set(RAM3_SHOW, "call\n");
                say("tel: ringing: CarPlay to the front (back to the screen before when the call is over)");
            }
        }
        if (a & CPA_RING_DOWN)
            ring_down();
        if (a & CPA_CALL_DOWN)
            call_down();
        if (a & CPA_RING_UP) {
            const int r = ring_up();
            if (r < 0) {
                ring_down();
                pthread_mutex_lock(&g_m);
                add(callplan_failed(&g_plan, CP_PATH_RING), "ring path failed");
                pthread_mutex_unlock(&g_m);
            }
        }
        if (a & CPA_CALL_UP) {
            const int r = call_up();
            if (r < 0) {
                call_down();
                pthread_mutex_lock(&g_m);
                add(callplan_failed(&g_plan, CP_PATH_CALL), "call path failed");
                pthread_mutex_unlock(&g_m);
            }
        }
        ui_if_asked();
        if (g_want[0] && ms_now() >= next_refresh) {   /* the want stays fresh for nbt_knob */
            char w[sizeof(g_want)];
            memcpy(w, g_want, sizeof(w));
            next_refresh = ms_now() + 1000;
            g_want_at = 0;
            want(w);
        }
        sleep_ms(20);
    }
    return 0;
}

void tel_start(void)
{
    /* wired and wireless alike */
    if (!g_mode || g_on)
        return;
    if (a2i_load(&g_a2i)) {
        say("tel: no liba2i_client.so: the calls play in CarPlay's sound");
        return;
    }
    g_ring.q = (short*)calloc(RING_Q, sizeof(short));
    pthread_mutex_init(&g_call.m, 0);
    g_call.cap = CALL_JB_MS * g_nad_rate / 1000;
    g_call.jb = (short*)calloc(g_call.cap, sizeof(short));
    if (!g_ring.q || !g_call.jb)
        return;
    {
        const char* j = getenv("NBT_CALL_JITTER");   /* "start,trim" in ms: CAR-INPUT(jitter-values) */
        const unsigned st0 = g_opt.wireless ? CALL_JB_START_W_MS : CALL_JB_START_MS;
        const unsigned tr0 = g_opt.wireless ? CALL_JB_TRIM_W_MS : CALL_JB_TRIM_MS;
        unsigned st = st0, tr = tr0;
        if (j && sscanf(j, "%u,%u", &st, &tr) == 2 && st >= 8 && tr > st && tr < CALL_JB_MS)
            say("tel: jitter buffer start %u ms, trim above %u ms (NBT_CALL_JITTER)", st, tr);
        else {
            st = st0;
            tr = tr0;
        }
        g_call.start = st * g_nad_rate / 1000;
        g_call.trim = tr * g_nad_rate / 1000;
    }
    callplan_init(&g_plan);
    flag_clear(TEL_WANT);
    g_want_n = (unsigned long)ms_now();   /* above any counter of an earlier run in this boot (its answers are old) */
    g_quit = 0;
    g_on = !pthread_create(&g_worker, 0, worker, 0);
    say("tel: the call runtime %s", g_on ? "runs" : "did NOT start");
}

void tel_stop(void)
{
    if (!g_on)
        return;
    pthread_mutex_lock(&g_m);
    add(callplan_reset(&g_plan), "CarPlay over");
    pthread_mutex_unlock(&g_m);
    sleep_ms(100);   /* the worker carries the downs out */
    g_quit = 1;
    pthread_join(g_worker, 0);
    g_on = 0;
    ring_down();
    call_down();
    want("");
}
