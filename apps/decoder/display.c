/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Valentin Radu. GNU GPL version 3 with the additional permission in NOTICE.md (GPLv3 parts). */

/* the three-picture mailbox and the display thread */
#include <errno.h>
#include <pthread.h>
#include <time.h>
#include "apps/decoder/base.h"
#include "apps/decoder/options.h"
#include "apps/decoder/car.h"
#include "apps/decoder/display.h"
#include "apps/decoder/window.h"

struct picture_box g_box = {.writing = 0, .newest = 1, .showing = 2, .lock = PTHREAD_MUTEX_INITIALIZER,
                                   .state = PTHREAD_COND_INITIALIZER};
/* g_box.posted is made in main(): it waits on CLOCK_MONOTONIC (the display thread's timed wait) */
clockid_t g_wait_clock = CLOCK_MONOTONIC;   /* the clock that wait really counts on (main()) */

/* pictures shown since the start (repeats not counted) and decoded stream size, for the frame rate overlay
 * (decoder.showfps); under g_box.lock */
unsigned long g_fps_shown;
int g_fps_w, g_fps_h;

static pthread_t g_display;   /* display_stop wakes and waits for it once g_quit is set */
static int g_display_started;

/* the newest picture; with nothing new for repeat_ms while the window is shown, the last one again, because the car
 * fades the window out when no picture comes for a short while (see README.md, Window policy) */
void display_pause(void)
{
    if (!g_display_started)
        return;
    pthread_mutex_lock(&g_box.lock);
    g_box.pause_req = 1;
    g_box.clear_have = 1;
    g_box.fresh = 0;
    pthread_cond_broadcast(&g_box.posted);
    while (!g_box.paused && !g_quit)
        pthread_cond_wait(&g_box.state, &g_box.lock);
    pthread_mutex_unlock(&g_box.lock);
}

void display_resume(void)
{
    if (!g_display_started)
        return;
    pthread_mutex_lock(&g_box.lock);
    g_box.pause_req = 0;
    pthread_cond_broadcast(&g_box.posted);
    pthread_mutex_unlock(&g_box.lock);
}

/* up to repeat_ms for a new picture; 1 when the last one is due again. On the clock g_box.posted waits on (main()):
 * the car sets its calendar clock while it runs, which ends a wait against it far too early or too late */
static int display_wait_repeat(void)
{
    struct timespec until;
    clock_gettime(g_wait_clock, &until);
    until.tv_nsec += g_opt.repeat_ms % 1000 * 1000000;
    until.tv_sec += g_opt.repeat_ms / 1000 + until.tv_nsec / 1000000000;
    until.tv_nsec %= 1000000000;
    return pthread_cond_timedwait(&g_box.posted, &g_box.lock, &until) == ETIMEDOUT && !g_box.fresh &&
           !g_box.pause_req;
}

static void* display_thread(void* arg)
{
    (void)arg;
    int have = 0;
    for (;;) {
        pthread_mutex_lock(&g_box.lock);
        int repeat = 0;
        for (;;) {
            if (g_quit) {
                pthread_cond_broadcast(&g_box.state);
                pthread_mutex_unlock(&g_box.lock);
                return 0;
            }
            if (g_box.clear_have) {
                have = 0;
                g_box.clear_have = 0;
            }
            if (g_box.pause_req) {
                g_box.paused = 1;
                pthread_cond_broadcast(&g_box.state);
                pthread_cond_wait(&g_box.posted, &g_box.lock);
                continue;
            }
            g_box.paused = 0;
            if (g_box.fresh || repeat)
                break;
            if (!have || g_win.shown != 1 || g_opt.repeat_ms <= 0) {
                pthread_cond_wait(&g_box.posted, &g_box.lock);
                continue;
            }
            if (display_wait_repeat())
                repeat = 1;
        }
        if (!repeat) {
            const int take = g_box.newest;
            g_box.newest = g_box.showing;
            g_box.showing = take;
            g_box.fresh = 0;
            have = 1;
            if (g_win.shown != 1)
                ++g_stat.hidden;
        }
        const int show = g_box.showing;
        pthread_mutex_unlock(&g_box.lock);
        if (g_win.shown == 1)
            car_present(&g_box.pic[show], repeat);
    }
}

void post_picture(int w, int h)
{
    static int started;
    pthread_mutex_lock(&g_box.lock);
    const int done = g_box.writing;
    g_box.writing = g_box.newest;
    g_box.newest = done;
    if (g_box.fresh)
        ++g_stat.replaced;
    g_box.fresh = 1;
    if (w > 0 && h > 0) {
        g_fps_w = w;
        g_fps_h = h;
    }
    pthread_cond_signal(&g_box.posted);
    pthread_mutex_unlock(&g_box.lock);
    if (!started) {
        started = 1;
        if (pthread_create(&g_display, 0, display_thread, 0) != 0) {
            decoder_say("display thread could not start");
            g_quit = 1;
        } else
            g_display_started = 1;
    }
}

void display_stop(void)
{
    if (g_display_started) {
        pthread_mutex_lock(&g_box.lock);
        pthread_cond_broadcast(&g_box.posted);
        pthread_mutex_unlock(&g_box.lock);
        pthread_join(g_display, 0);
        g_display_started = 0;
    }
}
