/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Valentin Radu. GNU GPL version 3 with the additional permission in NOTICE.md (GPLv3 parts). */

/* when the window is shown */
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include "core/contract/ram3_car.h"
#include "core/contract/ram3_screen.h"
#include "apps/decoder/base.h"
#include "apps/decoder/options.h"
#include "apps/decoder/car.h"
#include "apps/decoder/window.h"
#include "apps/decoder/overlay.h"

#define HIDDEN_FILE RAM3_HIDDEN

/* written by the HMI plugin: gear (2 = reverse) and parking assistant (1 = on screen) */
#define GEAR_FILE RAM3_GEAR
#define PDC_FILE RAM3_PDC
#define GEAR_REVERSE 2
#define PDC_ON 1

struct window_state g_win = {-1, 0, 0, 0, 0, 0, 1, 0};

static int session_running(long long now)
{
    if (now - g_win.state_read >= 500) {
        g_win.state_read = now;
        int running = 0;
        struct stat st;
        if (stat(STATE_FILE, &st) == 0 && time(0) - st.st_mtime <= 5) {
            char text[200] = "";
            const int fd = open(STATE_FILE, O_RDONLY);
            if (fd >= 0) {
                const ssize_t n = read(fd, text, sizeof(text) - 1);
                text[n > 0 ? n : 0] = 0;
                close(fd);
            }
            running = strstr(text, "state=running") != 0;
        }
        if (running) {
            g_win.stopped_since = 0;
            if (!g_win.running)
                decoder_say("session: running");
            g_win.running = 1;
        } else {
            if (!g_win.stopped_since)
                g_win.stopped_since = now;
            if (g_win.running && now - g_win.stopped_since >= 1500) {
                decoder_say("session: not running, window hidden");
                g_win.running = 0;
            }
        }
    }
    return g_win.running;
}

/* decoder.debuginteraction ("Debug interaction" in iDrive's Advanced settings) keeps the picture hidden while the
 * session, sound and input go on; looked at once a second */
static int debug_interaction(long long now)
{
    static long long at;
    static int on;
    if (now >= at) {
        at = now + 1000;
        const int v = access(RT_DIR "/decoder.debuginteraction", F_OK) == 0;
        if (v != on)
            decoder_say("debug interaction %s: picture %s", v ? "on" : "off", v ? "kept hidden" : "as usual");
        on = v;
    }
    return on;
}

/* first number in the file ('{"gear":2}'), -1 if none */
static int car_value(const char* path)
{
    char text[64];
    const int fd = open(path, O_RDONLY);
    if (fd < 0)
        return -1;
    const ssize_t n = read(fd, text, sizeof(text) - 1);
    close(fd);
    text[n > 0 ? n : 0] = 0;
    const char* d = text;
    while (*d && (*d < '0' || *d > '9'))
        ++d;
    return *d ? atoi(d) : -1;
}

/* 2: reverse engaged within 1 s, 1: parking assistant on, 0: neither; our picture must stop at once, because the
 * window server asserts and resets the unit without 0.25 s of silence before the camera's stream (docs/DECODER.md) */
static int camera_coming(long long now)
{
    static long long read_at, reverse_until;
    static int gear = -1, pdc = -1;
    if (now >= read_at) {
        read_at = now + 20;
        /* the plugin empties the file before writing: no number keeps the last value */
        const int g = car_value(GEAR_FILE), p = car_value(PDC_FILE);
        if (g >= 0) {
            if (g == GEAR_REVERSE && gear != GEAR_REVERSE)
                reverse_until = now + 1000;
            gear = g;
        }
        if (p >= 0)
            pdc = p;
    }
    return now < reverse_until ? 2 : pdc == PDC_ON;
}

void window_policy(void)
{
    const long long now = decoder_now_ms();
    const int camera = camera_coming(now);   /* 2: reverse engaged, 1: parking assistant on */
    /* a picture of this session first: the stream still holds the previous session's last one */
    int show = g_win.last_picture && access(HIDDEN_FILE, F_OK) != 0 && session_running(now) &&
               !debug_interaction(now) && camera != 2;
    if (show && g_opt.stale_ms && now - g_win.last_picture >= g_opt.stale_ms) {
        if (!g_win.stale_said)
            decoder_say("window: no picture for %ld ms, hidden", g_opt.stale_ms);
        g_win.stale_said = 1;
        show = 0;
    }
    if (show)
        g_win.hide_from = 0;
    else {
        if (!g_win.hide_from)
            g_win.hide_from = now + 400;
        if (g_win.shown == 1 && now < g_win.hide_from && !camera)
            show = 1;   /* not yet */
    }
    if (!g_car.ready || (show == g_win.shown && now < g_win.refresh_at)) {
        panel_policy();
        return;
    }
    if (show != g_win.shown)
        decoder_say("window: %s%s", show ? "shown" : "hidden",
            show || !camera ? "" : camera == 2 ? " at once (reverse)" : " at once (parking assistant)");
    window_set(show);
    g_win.shown = show;
    g_win.refresh_at = now + 2000;
    panel_policy();
}
