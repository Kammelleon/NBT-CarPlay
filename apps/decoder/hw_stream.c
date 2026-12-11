/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Valentin Radu. GNU GPL version 3 with the additional permission in NOTICE.md (GPLv3 parts). */

/* the car's stream for hardware decoding: set up or reconfigured when FFmpeg knows the stream */
#include <stdint.h>
#include <string.h>
#include <libavcodec/avcodec.h>
#include <libavutil/pixdesc.h>
#include "apps/decoder/base.h"
#include "apps/decoder/options.h"
#include "apps/decoder/car.h"
#include "apps/decoder/notice_ui.h"
#include "apps/decoder/display.h"
#include "apps/decoder/hw.h"
#include "apps/decoder/overlay.h"

/* reconfigure the open hardware stream in place for a new coded resolution; the frame sequence counter at CVideo +
 * 0x15c is kept across VideoConfigure (see README.md, Car video library) */
enum { CVIDEO_SEQ_AT = 0x15c };

/* the pictures held and the car's surfaces dropped before the stream is configured again */
static void hw_forget_surfaces(void)
{
    for (int i = 0; i < 3; ++i) {
        if (g_box.pic[i].hw)
            av_frame_unref(g_box.pic[i].hw);
        g_box.pic[i].surface = 0;
    }
    memset(g_hw.surf, 0, sizeof(g_hw.surf));
    memset(g_hw.table, 0, sizeof(g_hw.table));
    g_hw.in_a_row = 0;
    {
        int busy = 0;
        for (int i = 1; i <= HW_HANDLES; ++i)
            busy += g_hw.in_use[i] != 0;
        if (busy)
            decoder_say("hw: note: %d handle(s) still marked in_use before reconfigure", busy);
    }
}

static int car_reconfigure_hw(int w, int h, int pic_w, int pic_h)
{
    const int rows = shown_rows(pic_h);
    const struct rect source = {0, 0, (uint32_t)pic_w, (uint32_t)rows};
    const struct rect destination = {0, 0, (uint32_t)g_car.buf_w, (uint32_t)g_car.out_h};
    const struct conf_video conf = {(uint32_t)w, (uint32_t)h, 1.0f, (float)g_opt.fps, 0, DECODER_H264, 0, 0, 0,
                                    50000000u, 0, HW_HANDLES, STREAM_ID};
    void* nv = g_car.nv;
    uint32_t* const seq_slot = (uint32_t*)((uint8_t*)g_car.stream + CVIDEO_SEQ_AT);

    const int ui = ui_lock();
    display_pause();
    hw_forget_surfaces();

    panel_reset_for_reconfigure();

    const uint32_t saved_seq = *seq_slot;
    decoder_say("hw: reconfiguring stream %dx%d -> %dx%d (picture %dx%d, %d rows shown, buffers %dx%d, seq %u)",
                g_car.w, g_car.h, w, h, pic_w, pic_h, rows, g_car.buf_w, g_car.out_h, (unsigned)saved_seq);

    const int r = ((nv_configure_fn)nv_method(nv, NV_CONFIGURE))(nv, g_car.stream, &conf);
    *seq_slot = saved_seq;
    if (r < 0) {
        decoder_say("hw: VideoConfigure reconfigure %dx%d -> %dx%d failed 0x%08x", g_car.w, g_car.h, w, h, r);
        g_car.ready = 0;
        g_hw.active = 0;
        display_resume();
        ui_unlock(ui);
        return -1;
    }
    sub_mixer(w, h, g_car.buf_w, g_car.out_h);
    const int rs = ((nv_rect_fn)nv_method(nv, NV_SOURCE))(nv, g_car.stream, &source);
    const int rd = ((nv_rect_fn)nv_method(nv, NV_DEST))(nv, g_car.stream, &destination);
    g_car.w = w;
    g_car.h = h;
    panel_open();
    g_hw.reconf_first = 1;
    display_resume();
    ui_unlock(ui);
    decoder_say("hw: stream reconfigured to %dx%d (buffers %dx%d, src 0x%08x, dst 0x%08x, seq %u restored)", w, h,
                g_car.buf_w, g_car.out_h, rs, rd, (unsigned)*seq_slot);
    return 0;
}

/* FFmpeg asks for the output format once it knows the stream (SPS): the car decodes it if it takes the decoder */
enum AVPixelFormat hw_get_format(AVCodecContext* avctx, const enum AVPixelFormat* formats)
{
    const enum AVPixelFormat* f = formats;
    while (*f != AV_PIX_FMT_NONE && *f != AV_PIX_FMT_VDPAU)
        ++f;
    if (*f == AV_PIX_FMT_VDPAU && !g_hw.failed && !g_opt.bench) {
        const int w = avctx->coded_width, h = avctx->coded_height;
        if (g_car.ready && g_hw.active && (w != g_car.w || h != g_car.h)) {
            if (car_reconfigure_hw(w, h, avctx->width, avctx->height) != 0)
                return AV_PIX_FMT_NONE;
        }
        if (!g_car.ready) {
            const int rows = shown_rows(avctx->height);
            const struct rect source = {0, 0, (uint32_t)avctx->width, (uint32_t)rows};
            /* --rows: buffers of only those rows are copied 1:1; buffers of the whole coded height scale up and down
             * (--hw-scale or fallback) */
            const int direct = rows < h && !g_opt.hwscale;
            const struct rect destination = {0, 0, (uint32_t)w, (uint32_t)(direct ? rows : h)};
            const struct rect whole = {0, 0, (uint32_t)w, (uint32_t)h};
            decoder_say(
                "hw: stream %dx%d (picture %dx%d, %d rows shown), profile %d level %d: asking the car to decode it",
                w, h, avctx->width, avctx->height, rows, avctx->profile, avctx->level);
            int r = car_stream_with(w, h, DECODER_H264, HW_HANDLES, &source, &destination, direct ? rows : h);
            if (r != 0 && direct) {
                decoder_say("hw: the car refused %dx%d buffers, trying %dx%d (the rows scaled twice)", w, rows, w, h);
                r = car_stream_with(w, h, DECODER_H264, HW_HANDLES, &source, &whole, h);
            }
            if (r != 0) {
                decoder_say("hw: the car did not take the decoder, decoding on the CPU");
                g_hw.failed = 1;
                g_car.ready = 0;
            } else
                g_hw.active = 1;
        }
        if (g_hw.active)
            return AV_PIX_FMT_VDPAU;
    }
    while (*formats != AV_PIX_FMT_NONE && (av_pix_fmt_desc_get(*formats)->flags & AV_PIX_FMT_FLAG_HWACCEL))
        ++formats;
    return *formats;
}
