/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Valentin Radu. GNU GPL version 3 with the additional permission in NOTICE.md (GPLv3 parts). */

/* decoded pictures to the display thread */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <libavcodec/avcodec.h>
#include "apps/decoder/base.h"
#include "apps/decoder/options.h"
#include "apps/decoder/car.h"
#include "apps/decoder/display.h"
#include "apps/decoder/window.h"
#include "apps/decoder/hw.h"
#include "apps/decoder/decode.h"

/* I420 to NV12 into the picture being written */
static void to_nv12(const AVFrame* f, struct picture* p)
{
    const int h = shown_rows(f->height);
    for (int row = 0; row < h; ++row)
        memcpy(p->y + (size_t)row * g_car.w, f->data[0] + (size_t)row * f->linesize[0], (size_t)f->width);
    for (int row = 0; row < h / 2; ++row) {
        const uint8_t* u = f->data[1] + (size_t)row * f->linesize[1];
        const uint8_t* v = f->data[2] + (size_t)row * f->linesize[2];
        uint8_t* out = p->uv + (size_t)row * g_car.w;
        for (int x = 0; x < f->width / 2; ++x) {
            out[0] = u[x];
            out[1] = v[x];
            out += 2;
        }
    }
}

/* a picture of this session came: the window may show it again */
static void picture_arrived(void)
{
    const long long now = decoder_now_ms();
    if (g_win.last_picture && now - g_win.last_picture >= 1000)
        decoder_say("decoder: %lld ms without a picture%s", now - g_win.last_picture,
            g_win.stale_said ? ", shown again" : "");
    g_win.last_picture = now;
    g_win.stale_said = 0;
}

/* --hw: the surface the car decoded into to the display thread, its frame held with it */
static void picture_out_hw(const AVFrame* f)
{
    const int handle = (int)(intptr_t)f->data[3];
    if (handle < 1 || handle > HW_HANDLES || !g_hw.surf[handle]) {
        ++g_stat.errors;
        return;
    }
    picture_arrived();
    struct picture* p = &g_box.pic[g_box.writing];
    av_frame_unref(p->hw);   /* its surface may be decoded into again */
    if (av_frame_ref(p->hw, f) < 0) {
        ++g_stat.errors;
        return;
    }
    p->surface = g_hw.surf[handle];
    p->number = g_stat.total;
    post_picture(f->width > 0 ? f->width : g_car.w, f->height > 0 ? f->height : g_car.h);
}

/* the CPU path's first picture: the car's stream and the three pictures sized like it; -1 when the program ends */
static int picture_first_stream(const AVFrame* f)
{
    decoder_say("decoder: first picture %dx%d%s", f->width, f->height,
        shown_rows(f->height) < f->height ? ", top rows only" : "");
    if (car_stream(f->width & ~1, shown_rows(f->height) & ~1) != 0) {
        g_quit = 1;
        return -1;
    }
    for (int i = 0; i < 3; ++i) {
        g_box.pic[i].y = (uint8_t*)malloc((size_t)g_car.w * g_car.h);
        g_box.pic[i].uv = (uint8_t*)malloc((size_t)g_car.w * g_car.h / 2);
        if (!g_box.pic[i].y || !g_box.pic[i].uv) {
            decoder_say("out of memory");
            g_quit = 1;
            return -1;
        }
    }
    return 0;
}

/* a decoded picture to the display thread */
void picture_out(const AVFrame* f)
{
    if (g_opt.bench)
        return;
    if (f->format == AV_PIX_FMT_VDPAU) {
        picture_out_hw(f);
        return;
    }
    if (f->format != AV_PIX_FMT_YUV420P && f->format != AV_PIX_FMT_YUVJ420P) {
        ++g_stat.errors;
        return;
    }
    if (!g_car.ready && picture_first_stream(f) != 0)
        return;
    if (f->width > g_car.w || shown_rows(f->height) > g_car.h) {
        ++g_stat.errors;   /* larger than the stream set up for the first picture */
        return;
    }
    picture_arrived();
    struct picture* p = &g_box.pic[g_box.writing];
    to_nv12(f, p);
    p->number = g_stat.total;
    post_picture(f->width, f->height);
}
