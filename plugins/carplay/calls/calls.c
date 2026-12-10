/* SPDX-License-Identifier: GPL-3.0-only
 * nbt_carplay: the CarPlay-only call mode, state and start and stop */

/* Copyright (C) 2026 Valentin Radu */
#include "plugins/carplay/calls/telephony.h"

#define MODE_FILE RAM3_CP_BT_MODE

#define NAD16_FILE "/var/opt/hmi/data/rw/NbtAndroidAutoRT/nad-16k"

static int g_mode;

unsigned calls_nad_rate = 8000;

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
        calls_nad_rate = 16000;
    if (g_mode)
        say("tel: Maintain Bluetooth off: CarPlay-only calls, the NAD links at %u Hz; telephony offered %s", calls_nad_rate,
            g_opt.wireless ? "as Opus (wireless), resampled" : "at that rate (wired)");
}

int tel_mode(void)
{
    return g_mode;
}

unsigned tel_nad_rate(void)
{
    return calls_nad_rate;
}

pthread_mutex_t calls_mutex = PTHREAD_MUTEX_INITIALIZER;   /* g_plan, g_pending */

struct callplan calls_plan;

int calls_pending;            /* actions not carried out yet */

int calls_on;                 /* the runtime runs (the mode, wired) */

volatile int calls_quit;

static pthread_t g_worker;

struct a2i calls_a2i;

uint32_t calls_now32(void)
{
    return (uint32_t)ms_now();
}

void calls_add(int actions, const char* why)
{
    if (actions)
        say("tel: %s -> actions 0x%02x (%s)", why, actions, callplan_phase_name(calls_plan.phase));
    calls_pending |= actions;
}

void tel_call_state(int status, int direction, const unsigned char* uuid, unsigned uuid_n)
{
    uint32_t h = 0;
    unsigned i;
    if (!calls_on)
        return;
    if (uuid && uuid_n) {   /* FNV-1a of the CallUUID: tells a second call from the first */
        h = 2166136261u;
        for (i = 0; i < uuid_n; ++i)
            h = (h ^ uuid[i]) * 16777619u;
        if (!h)
            h = 1;
    }
    pthread_mutex_lock(&calls_mutex);
    calls_add(callplan_state(&calls_plan, status, direction, h, calls_now32()), "call state");
    pthread_mutex_unlock(&calls_mutex);
}

void tel_stream(const char* audio_type, int open)
{
    if (!calls_on || !audio_type || strcmp(audio_type, "telephony"))
        return;
    pthread_mutex_lock(&calls_mutex);
    calls_add(callplan_telephony(&calls_plan, open, calls_now32()), open ? "telephony stream open" : "telephony stream closed");
    pthread_mutex_unlock(&calls_mutex);
}

int tel_route(const char* audio_type)
{
    int r = CP_ROUTE_MIX;
    if (!calls_on || !audio_type)
        return r;
    pthread_mutex_lock(&calls_mutex);
    if (!strcmp(audio_type, "alert"))
        r = callplan_alert_route(&calls_plan);
    else if (!strcmp(audio_type, "telephony"))
        r = callplan_telephony_route(&calls_plan);
    pthread_mutex_unlock(&calls_mutex);
    return r;
}

int tel_mic_held(void)   /* MIC_HOLD .. MIC_FREE: the plan is not idle */
{
    int r;
    if (!calls_on)
        return 0;
    pthread_mutex_lock(&calls_mutex);
    r = callplan_mic_held(&calls_plan);
    pthread_mutex_unlock(&calls_mutex);
    return r;
}

/* our microphone is down: our capture closed and Siri's scenario gone (nbt_knob removes it with the want file) */
int tel_mic_down(void)
{
    return !mic_capture_open() && access(RAM3_CP_SIRI_MIC_OK, F_OK) != 0;
}

void tel_start(void)
{
    /* wired and wireless alike */
    if (!g_mode || calls_on)
        return;
    if (a2i_load(&calls_a2i)) {
        say("tel: no liba2i_client.so: the calls play in CarPlay's sound");
        return;
    }
    calls_ring.q = (short*)calloc(RING_Q, sizeof(short));
    pthread_mutex_init(&calls_call.m, 0);
    calls_call.cap = CALL_JB_MS * calls_nad_rate / 1000;
    calls_call.jb = (short*)calloc(calls_call.cap, sizeof(short));
    if (!calls_ring.q || !calls_call.jb)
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
        calls_call.start = st * calls_nad_rate / 1000;
        calls_call.trim = tr * calls_nad_rate / 1000;
    }
    callplan_init(&calls_plan);
    flag_clear(TEL_WANT);
    calls_want_n = (unsigned long)ms_now();   /* above any counter of an earlier run in this boot (its answers are old) */
    calls_quit = 0;
    calls_on = !pthread_create(&g_worker, 0, calls_worker, 0);
    say("tel: the call runtime %s", calls_on ? "runs" : "did NOT start");
}

void tel_stop(void)
{
    if (!calls_on)
        return;
    pthread_mutex_lock(&calls_mutex);
    calls_add(callplan_reset(&calls_plan), "CarPlay over");
    pthread_mutex_unlock(&calls_mutex);
    sleep_ms(100);   /* the worker carries the downs out */
    calls_quit = 1;
    pthread_join(g_worker, 0);
    calls_on = 0;
    calls_ring_down();
    calls_down();
    calls_want("");
}
