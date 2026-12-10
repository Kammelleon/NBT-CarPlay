/* SPDX-License-Identifier: GPL-3.0-only
 * nbt_carplay: media pause, skip and the playing state of the audio streams */

/* Copyright (C) 2026 Valentin Radu */
#include "plugins/carplay/audio/engine.h"

struct stream g_s[3];   /* types 100, 101, 102 */

/* A call over CarPlay. The iPhone pauses and resumes its music for its own calls itself; while the call stream is open
 * any music that still comes is not heard (taken from its queue, so none piles up). */
volatile int g_calls;

volatile int audio_playing;

int g_call_on;                     /* the iPhone has a call (iAP2 call state, link/iap2/iap2.c) */

int g_call_played;                 /* ... and its music played when it began */

volatile unsigned g_call_gen;      /* +1 at each call's start */

#define SKIP_FILE RAM3_CP_SKIP_MS

struct quiet_state g_quiet;

void quiet_end(const char* why)   /* with g_m held */
{
    say("audio: %s, media taken (%u packets ignored in %lld ms)", why, g_quiet.ignored, ms_now() - g_quiet.since);
    g_quiet.on = 0;
}

static void quiet_start(int kind, const char* why)
{
    unsigned n;
    pthread_mutex_lock(&g_m);
    n = g_q[Q_MEDIA].count;
    g_q[Q_MEDIA].rd = g_q[Q_MEDIA].count = 0;
    g_q[Q_MEDIA].waiting = 1;
    g_quiet.on = kind;
    g_quiet.saw_paused = !audio_playing;
    g_quiet.since = ms_now();
    g_quiet.ignored = 0;
    ++g_quiet.gen;
    pthread_mutex_unlock(&g_m);
    say("audio: %s key: %u queued media frames dropped", why, n);
}

/* wireless only: over the cable the media is LPCM on stream 100, sent as it plays, and the keys were fine as they were */
void audio_media_pause(void)
{
    if (!g_opt.wireless)
        return;
    quiet_start(QUIET_PAUSE, "pause");
}

void audio_media_skip(void)
{
    char b[16];
    if (!g_opt.wireless)
        return;
    const int n = file_read(SKIP_FILE, b, sizeof(b) - 1);
    int ms = 0;
    if (n > 0) {
        b[n] = 0;
        ms = atoi(b);
    }
    /* Match iOS's audioLatencyMs (1000 ms) so no tail of the previous track leaks through, and arm the same 500 ms
     * one-shot startup preroll as fresh SETUP so the post-skip streaming gap never causes underrun stutters. */
    g_quiet.skip_ms = ms >= 100 && ms <= 3000 ? (unsigned)ms : 1000;
    quiet_start(QUIET_SKIP, "next / previous");
    pthread_mutex_lock(&g_m);
    g_q[Q_MEDIA].start_reserve = RATE / 2;
    pthread_mutex_unlock(&g_m);
}

void audio_media_resume(void)
{
    pthread_mutex_lock(&g_m);
    if (g_quiet.on)
        quiet_end("play key");
    pthread_mutex_unlock(&g_m);
}

void audio_main_audio_active(void)
{
    pthread_mutex_lock(&g_m);
    if (g_quiet.on == QUIET_PAUSE && g_quiet.saw_paused)
        quiet_end("MainAudio active");
    pthread_mutex_unlock(&g_m);
}

void audio_track_changed(void)
{
    if (g_quiet.on == QUIET_SKIP)
        say("audio: new track reported (%lld ms after the key)", ms_now() - g_quiet.since);
}

void audio_set_playing(int playing)
{
    pthread_mutex_lock(&g_m);
    {
        const int was = audio_playing;
        audio_playing = playing;
        if (g_quiet.on == QUIET_PAUSE && !playing)
            g_quiet.saw_paused = 1;
        else if (g_quiet.on == QUIET_PAUSE && playing && g_quiet.saw_paused)
            quiet_end("playing again");
        else if (g_opt.wireless && !g_quiet.on && was && !playing) {
            /* Paused via CarPlay screen / iPhone: flush buffered audio at once and ignore the ~7 s of trailing
             * packets the iPhone sends before TEARDOWN so pause is responsive and the queue does not balloon. */
            const unsigned n = g_q[Q_MEDIA].count;
            g_q[Q_MEDIA].rd = g_q[Q_MEDIA].count = 0;
            g_q[Q_MEDIA].waiting = 1;
            g_quiet.on = QUIET_PAUSE;
            g_quiet.saw_paused = 1;
            g_quiet.since = ms_now();
            g_quiet.ignored = 0;
            ++g_quiet.gen;
            say("audio: paused on iPhone / screen: %u queued media frames dropped", n);
        }
    }
    pthread_mutex_unlock(&g_m);
}

/* with g_m held: whether arriving media is ignored now */
int media_quiet(void)
{
    if (g_quiet.on == QUIET_PAUSE && !g_quiet.saw_paused && ms_now() - g_quiet.since > 1500)
        quiet_end("no pause reported");
    else if (g_quiet.on == QUIET_SKIP && ms_now() - g_quiet.since >= (long long)g_quiet.skip_ms)
        quiet_end("the iPhone's audio lead passed");
    if (g_quiet.on)
        ++g_quiet.ignored;
    return g_quiet.on;
}
