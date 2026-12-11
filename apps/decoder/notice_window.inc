/* SPDX-License-Identifier: GPL-3.0-only */

/* stability notice window, stream priming and refresh */
/* Copyright (C) 2026 Valentin Radu */

enum { NOTICE_REPEAT_MS = 33 };
static int g_notice_window;
static int g_notice_kick;
static int g_boot_prime;
static int g_boot_priming;
static volatile int g_stream_primed;
static long long g_notice_refresh_at;

static void notice_window(int on, int kick)
{
    pthread_mutex_lock(&g_box.lock);
    g_notice_window = on;
    if (kick)
        g_notice_kick = 1;
    pthread_cond_signal(&g_box.posted);
    pthread_mutex_unlock(&g_box.lock);
}

static void notice_out(int phone)
{
    if (g_boot_priming && !g_stream_primed) {
        g_boot_priming = 0;
        pthread_mutex_lock(&g_box.lock);
        g_boot_prime = 0;
        pthread_mutex_unlock(&g_box.lock);
    }
    if (g_notice.on) {
        notice_window(0, 0);
        g_car.unview(g_car.wal, g_car.window);
        if (!phone)
            g_car.visible(g_car.wal, g_car.window, 0);
        g_notice.on = 0;
        g_notice_refresh_at = 0;
        decoder_say("notice: window hidden");
    }
    if (g_sub.notice_in) {
        sub_put(g_notice.x, g_notice.y, g_notice.w, g_notice.h, 0);
        g_sub.notice_in = 0;
        notice_under_again();
        sub_commit();
        decoder_say("notice: out of the picture");
    }
}

static void notice_refresh(int phone, int moved, long long now)
{
    if (!phone && (!g_notice.on || moved || now >= g_notice_refresh_at)) {
        const int was_on = g_notice.on;
        const struct { uint32_t id; uint16_t z, pad; } order = {(uint32_t)g_car.window, 64, 0};
        if (!was_on)
            notice_window(1, 1);
        g_car.place(g_car.wal, g_car.window, (unsigned long)g_notice.x, (unsigned long)g_notice.y,
                    (unsigned long)g_notice.w, (unsigned long)g_notice.h);
        g_car.viewport(g_car.wal, g_car.window, (unsigned long)g_notice.x, (unsigned long)g_notice.y,
                       (unsigned long)g_notice.w, (unsigned long)g_notice.h);
        g_car.order(g_car.wal, &order, 1);
        g_car.visible(g_car.wal, g_car.window, 1);
        if (!was_on || moved)
            decoder_say("notice: window %s at %d,%d, %dx%d (alone over iDrive)", was_on ? "moved" : "shown", g_notice.x,
                g_notice.y, g_notice.w, g_notice.h);
        g_notice.on = 1;
        g_notice_refresh_at = now + (!was_on ? 250 : 2000);
        if (was_on && moved)
            notice_window(1, 1);
    }
}

static int notice_redraw(int look, int secs, int recolour, int* moved)
{
    if (!g_sub.notice_in || g_notice.drawn_state != g_notice.state || g_notice.drawn_secs != secs ||
        g_notice.drawn_look != look || recolour) {
        const int ox = g_notice.x, oy = g_notice.y, ow = g_notice.w, oh = g_notice.h, was = g_sub.notice_in;
        g_notice.secs = secs;
        if (notice_draw(look, g_sub.fw, g_sub.fh) != 0)
            return -1;
        *moved = ox != g_notice.x || oy != g_notice.y || ow != g_notice.w || oh != g_notice.h;
        if (was && (*moved || g_notice.drawn_look != look)) {
            sub_put(ox, oy, ow, oh, 0);
            notice_under_again();
        }
        g_sub.notice_in = 1;
        notice_on_top();
        if (!was)
            decoder_say("notice: in the picture (%s), %dx%d at %d,%d",
                look ? "alone over iDrive" : "over the phone's picture",
                g_notice.w, g_notice.h, g_notice.x, g_notice.y);
        g_sub.notice_in = 1;
        g_notice.drawn_state = g_notice.state;
        g_notice.drawn_secs = secs;
        g_notice.drawn_look = look;
        g_notice.vol_in = g_sub.vol_in;
        sub_commit();
        if (g_notice.on)
            notice_window(1, 1);
    }
    return 0;
}

void notice_apply(long long now)
{
    notice_read(now);
    const int phone = g_win.shown == 1;
    const int camera = g_notice.state != NOTICE_NONE && !phone ? camera_coming(now) : 0;
    const char* why = g_notice.state == NOTICE_NONE ? 0
                      : !g_car.ready || !g_panel.ok || !g_sub.frame
                          ? "no car stream yet (the boot picture or the first phone picture) or no subpicture"
                      : phone   ? 0
                      : camera  ? "the camera is coming (reverse or the parking assistant)"
                      : !g_car.wal || !g_car.viewport
                          ? "no setViewport in the window library: over the phone's picture only"
                      : !g_box.have ? "no picture in the stream yet"
                                    : 0;
    if (why && why != g_notice.why)
        decoder_say("notice: not shown: %s", why);
    g_notice.why = why;
    if (g_notice.state == NOTICE_NONE || why) {
        notice_out(phone);
        return;
    }
    const int look = phone ? 0 : 1, secs = notice_secs(now);
    if (phone && g_notice.on) {
        notice_window(0, 0);
        g_car.unview(g_car.wal, g_car.window);
        g_notice.on = 0;
        g_notice_refresh_at = 0;
        decoder_say("notice: over the phone's picture");
    }
    const int recolour = notice_palette(g_notice.state == NOTICE_CHECKING ? 1 : 2);
    int moved = 0;
    if (notice_redraw(look, secs, recolour, &moved) != 0)
        return;
    /* let WalServer create its stream window before setting its geometry */
    if (!phone && !g_stream_primed) {
        if (!g_boot_priming) {
            g_boot_priming = 1;
            pthread_mutex_lock(&g_box.lock);
            g_boot_prime = BUFFERS;
            pthread_cond_signal(&g_box.posted);
            pthread_mutex_unlock(&g_box.lock);
        }
        return;
    }
    notice_refresh(phone, moved, now);
}
