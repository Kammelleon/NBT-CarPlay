/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Valentin Radu. GNU GPL version 3 with the additional permission in NOTICE.md (GPLv3 parts). */

/* pictures handed to the car */
#include <pthread.h>
#include <stdint.h>
#include <string.h>
#include "apps/decoder/base.h"
#include "apps/decoder/options.h"
#include "apps/decoder/car.h"
#include "apps/decoder/display.h"
#include "apps/decoder/window.h"

/* the trip computer box is in the stream's mixer (panel code), and a VideoRenderFrame failed while it was */
volatile int g_sub_live, g_sub_failed;

static unsigned long g_turn;

/* a picture handed to the car (VideoRenderFrame's result r) counted for the statistics; sample_us is what the caller
 * timed: VideoRenderFrame for a hardware surface, VideoFrame for a CPU picture */
static void present_count(int r, int repeat, long long sample_us)
{
    if (r < 0 && g_sub_live)
        g_sub_failed = 1;
    pthread_mutex_lock(&g_box.lock);
    if (r < 0)
        ++g_stat.present_errors;
    else if (repeat)
        ++g_stat.repeated;
    else {
        ++g_stat.shown;
        ++g_fps_shown;
    }
    g_stat.upload_us += sample_us;
    if (sample_us > g_stat.upload_max)
        g_stat.upload_max = sample_us;
    pthread_mutex_unlock(&g_box.lock);
}

/* --hw: show a surface the car decoded (no copy) */
static void car_present_surface(const struct picture* p, int repeat)
{
    uint8_t params[64];
    memset(params, 0, sizeof(params));
    params[0] = PICTURE_FRAME;
    memcpy(params + 0xc, &p->surface, sizeof(p->surface));   /* the surface to show (0 = the one VideoFrame filled) */
    params[0x14] = 1;
    const long long t0 = decoder_now_us();
    const int r = ((nv_render_fn)nv_method(g_car.nv, NV_RENDER))(g_car.nv, g_car.buffers[g_turn++ % BUFFERS],
                                                                g_car.stream, params);
    const long long dt = decoder_now_us() - t0;
    if (r < 0)
        decoder_say("video: VideoRenderFrame failed 0x%08x (picture %lu, surface %p)", r, p->number, p->surface);
    present_count(r, repeat, dt);
}

/* upload and present one picture; the buffer turns over with every picture the car took */
void car_present(const struct picture* p, int repeat)
{
    static unsigned long presented;
    if (p->surface) {
        car_present_surface(p, repeat);
        return;
    }
    const uint8_t* planes[3] = {p->y, p->uv, 0};
    const uint32_t pitches[3] = {(uint32_t)g_car.w, (uint32_t)g_car.w, 0};
    const int64_t pts = (int64_t)++presented * 1000000 / g_opt.fps;   /* every hand-over, repeats too */
    const long long t0 = decoder_now_us();
    int r = ((nv_frame_fn)nv_method(g_car.nv, NV_FRAME))(g_car.nv, g_car.stream, FORMAT_NV12, planes, pitches, pts,
                                                         PICTURE_FRAME, 0);
    const long long dt = decoder_now_us() - t0;
    if (r < 0) {
        decoder_say("video: VideoFrame failed 0x%08x after %lld ms (picture %lu)", r, dt / 1000, p->number);
        pthread_mutex_lock(&g_box.lock);
        ++g_stat.present_errors;
        pthread_mutex_unlock(&g_box.lock);
        return;
    }
    uint8_t params[64];
    memset(params, 0, sizeof(params));
    params[0] = PICTURE_FRAME;
    params[0x14] = 1;   /* set on the car since the first working picture; its meaning is not traced in the library */
    r = ((nv_render_fn)nv_method(g_car.nv, NV_RENDER))(g_car.nv, g_car.buffers[g_turn++ % BUFFERS], g_car.stream,
                                                      params);
    if (r < 0)
        decoder_say("video: VideoRenderFrame failed 0x%08x (picture %lu)", r, p->number);
    present_count(r, repeat, dt);
}
