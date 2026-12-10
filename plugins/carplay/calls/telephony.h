/* SPDX-License-Identifier: GPL-3.0-only
 * nbt_carplay: names the call files of CarPlay share */

/* Copyright (C) 2026 Valentin Radu */
#ifndef PLUGINS_CARPLAY_CALLS_TELEPHONY_H
#define PLUGINS_CARPLAY_CALLS_TELEPHONY_H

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

#define TEL_WANT RAM3_CP_TEL_WANT
#define TEL_HAVE RAM3_CP_TEL_HAVE
#define TEL_FOREIGN RAM3_CP_TEL_FOREIGN   /* nbt_knob: a telephone connection of someone else (its id) */
extern unsigned calls_nad_rate;
extern pthread_mutex_t calls_mutex;
extern struct callplan calls_plan;
extern int calls_pending;
extern int calls_on;
extern volatile int calls_quit;
extern struct a2i calls_a2i;
uint32_t calls_now32(void);
void calls_add(int actions, const char* why);
int tel_mic_down(void);
extern char calls_want_text[16];
extern unsigned long calls_want_n;
extern long long calls_want_at;
void calls_want(const char* what);
int calls_have(const char* what);
int calls_wait_have(const char* what, unsigned ms, int abort_on);
#define RING_RATE 44100u
#define RING_Q (RING_RATE * 2u)            /* 2 s of the ringtone, mono */
struct ring_state {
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
};
extern struct ring_state calls_ring;
int calls_ring_up(void);
void calls_ring_down(void);
#define CALL_FRAME 64u        /* samples per write (128 bytes) */
#define CALL_JB_MS 500u
#define CALL_JB_START_MS 60u
#define CALL_JB_TRIM_MS 200u
/* wireless (Wi-Fi to the bridge board, then the iPhone): its packets come less evenly than over the cable */
#define CALL_JB_START_W_MS 100u
#define CALL_JB_TRIM_W_MS 300u
#define UPLINK_N 16384u       /* natp's uplink for the iPhone's microphone: 2 s at 8 kHz */
struct call_audio_state {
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
};
extern struct call_audio_state calls_call;
void calls_jb_take(short* o, unsigned k);
void* call_writer(void* arg);
int call_may_die(void);   /* the focus has been up long enough for a failing link to mean a dead one */
int calls_up(void);
void calls_down(void);
void* calls_worker(void* arg);

#endif
