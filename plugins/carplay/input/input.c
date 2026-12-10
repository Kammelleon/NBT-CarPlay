/* SPDX-License-Identifier: GPL-3.0-only
 * nbt_carplay: the iDrive controller and the steering wheel keys to CarPlay. */

/* Copyright (C) 2026 Valentin Radu */
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "plugins/carplay/carplay.h"
#include "core/contract/ram3_phone.h"

static int g_select, g_back, g_home;

enum { TILT = 127, TILT_MS = 80 };

static void knob(int x, int y, int wheel)
{
    unsigned char r[4];
    r[0] = (unsigned char)((g_select ? 1 : 0) | (g_home ? 2 : 0) | (g_back ? 4 : 0));
    r[1] = (unsigned char)(signed char)x;
    r[2] = (unsigned char)(signed char)y;
    r[3] = (unsigned char)(signed char)wheel;
    airplay_hid(HID_KNOB, r, 4);
}

static void media(unsigned code)
{
    unsigned char r = (unsigned char)code;
    airplay_hid(HID_MEDIA, &r, 1);
    r = 0;
    airplay_hid(HID_MEDIA, &r, 1);
}

void input_media_key(unsigned code)   /* carplay.h: the media HID now, 1 play, 2 pause */
{
    media(code);
}

/* the telephony HID: one byte, the index into the descriptor's usages (1 = hook switch, 3 = drop), then 0 */
static void phone(unsigned code)
{
    unsigned char r = (unsigned char)code;
    airplay_hid(HID_PHONE, &r, 1);
    r = 0;
    airplay_hid(HID_PHONE, &r, 1);
}

static void line(const char* l)
{
    unsigned code;
    int value;
    if (sscanf(l, "R %u %d", &code, &value) == 2) {
        if (g_opt.knob_invert)
            value = -value;
        while (value) {
            const int step = value > 127 ? 127 : value < -127 ? -127 : value;
            knob(0, 0, step);
            value -= step;
        }
        knob(0, 0, 0);
        return;
    }
    if (sscanf(l, "K %u %d", &code, &value) != 2)
        return;
    if (value && (code == 85 || code == 126 || code == 127 || code == 87 || code == 88))
        audio_key_ms = ms_now();   /* the driver's media key: no more play after a call (audio/audio.c) */
    switch (code) {
    case 19:
    case 20:
    case 21:
    case 22:
        if (value) {
            knob(code == 21 ? -TILT : code == 22 ? TILT : 0, code == 19 ? -TILT : code == 20 ? TILT : 0, 0);
            usleep(TILT_MS * 1000);
            knob(0, 0, 0);
        }
        break;
    case 23:
        g_select = value != 0;
        knob(0, 0, 0);
        break;
    case 4:
        g_back = value != 0;
        knob(0, 0, 0);
        break;
    case 3:
        g_home = value != 0;
        knob(0, 0, 0);
        break;
    case 85:
        if (value) {
            media(3);
            if (audio_playing)   /* this press pauses */
                audio_media_pause();
            else
                audio_media_resume();
        }
        break;
    case 126:
        if (value) {
            media(1);
            audio_media_resume();
        }
        break;
    case 127:
        if (value) {
            media(2);
            if (audio_playing)
                audio_media_pause();
        }
        break;
    case 87:
        if (value) {
            media(4);
            if (audio_playing)
                audio_media_skip();
        }
        break;
    case 88:
        if (value) {
            media(5);
            if (audio_playing)
                audio_media_skip();
        }
        break;
    case 84:
        if (value)
            airplay_siri();
        break;
    case 65537:   /* MEDIA (nbt_knob, "Forward to CarPlay / Android Auto": MEDIA): CarPlay's Now Playing screen
                     * (nowplaying:, the current music / audio app; carplay.media-url replaces it). */
        if (value) {
            char url[96] = "nowplaying:", b[96];
            const int k = file_read("/var/opt/hmi/data/rw/NbtAndroidAutoRT/carplay.media-url", b, sizeof(b) - 1);
            if (k > 0) {
                b[k] = 0;
                b[strcspn(b, "\r\n")] = 0;
                if (b[0])
                    snprintf(url, sizeof(url), "%s", b);
            }
            airplay_request_ui(url);
            say("input: MEDIA: the iPhone asked for %s (carplay.media-url replaces it)", url);
        }
        break;
    case 65538:   /* NAVIGATION (nbt_knob, "NAV to CarPlay / Android Auto"): the navigation app, requestUI maps: */
        if (value) {
            char url[96] = "maps:", b[96];
            const int k = file_read("/var/opt/hmi/data/rw/NbtAndroidAutoRT/carplay.nav-url", b, sizeof(b) - 1);
            if (k > 0) {
                b[k] = 0;
                b[strcspn(b, "\r\n")] = 0;
                if (b[0])
                    snprintf(url, sizeof(url), "%s", b);
            }
            airplay_request_ui(url);
            say("input: NAV: the iPhone asked for %s (requestUI; carplay.nav-url replaces it)", url);
        }
        break;
    case 79:
        if (value && access(RAM3_CALL, F_OK) == 0)
            say("input: phone button, call %d: the car's telephone has it, iDrive answers / ends it", g_call_status);
        else if (value) {
            const int st = g_call_status;
            /* the hook switch answers a ringing call and resumes a held one, but on an active call it sometimes ended
             * it and sometimes put it on hold; Drop ends it (and cancels a call being dialled) */
            if (st == 2 || st == 5) {
                say("input: phone button, call %d: hook switch", st);
                phone(1);
            } else if (st == 1 || st == 3 || st == 4) {
                say("input: phone button, call %d: drop", st);
                phone(3);
            } else
                say("input: phone button, no call");
        }
        break;
    default:
        break;
    }
}

static void* input_thread(void* arg)
{
    char buf[512];
    unsigned n = 0, skipped = 0;
    int fd, skipping = 0;
    (void)arg;
    /* read and write: the FIFO never reports end of file while nbt_knob is restarted */
    fd = open(g_opt.input, O_RDWR);
    if (fd < 0) {
        say("input: %s: %s (no knob)", g_opt.input, strerror(errno));
        return 0;
    }
    say("input: key lines from %s", g_opt.input);
    while (!g_stop) {
        ssize_t r;
        char *p, *e;
        if (n >= sizeof(buf) - 1) {   /* no line end in a full buffer: the rest of this line is skipped too */
            if (!skipping && skipped++ < 5)
                say("input: a line longer than %u bytes: skipped", (unsigned)sizeof(buf) - 1);
            skipping = 1;
            n = 0;
        }
        r = read(fd, buf + n, sizeof(buf) - 1 - n);
        if (r < 0 && errno == EINTR)
            continue;
        if (r <= 0)
            break;
        n += (unsigned)r;
        buf[n] = 0;
        p = buf;
        while ((e = strchr(p, '\n')) != 0) {
            *e = 0;
            if (skipping)   /* the end of the skipped line */
                skipping = 0;
            else if (airplay_connected())
                line(p);
            p = e + 1;
        }
        n = (unsigned)(buf + n - p);
        memmove(buf, p, n);
    }
    close(fd);
    return 0;
}

void input_start(void)
{
    pthread_t t;
    if (!g_opt.input || !g_opt.input[0])
        return;
    if (!pthread_create(&t, 0, input_thread, 0))
        pthread_detach(t);
}
