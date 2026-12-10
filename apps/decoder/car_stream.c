/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Valentin Radu. GNU GPL version 3 with the additional permission in NOTICE.md (GPLv3 parts). */

/* the car's video stream: set up and handed back */
#include <pthread.h>
#include <stdint.h>
#include "apps/decoder/base.h"
#include "apps/decoder/options.h"
#include "apps/decoder/car.h"
#include "apps/decoder/display.h"
#include "apps/decoder/overlay.h"

/* ICallback for VideoOpen: nothing to report with decoder type 0, every method returns 0 */
static int callback_nothing(void) { return 0; }
static void* g_callback_methods[32];
static struct { void** methods; } g_callback = {g_callback_methods};

static void car_release(int streamed);

/* the stream is set up: its sizes noted, and native_service told */
static void car_stream_ready(int w, int h, uint32_t decoder, int out_h)
{
    g_car.w = w;
    g_car.h = h;
    g_car.buf_w = w;
    g_car.out_h = out_h;
    g_car.ready = 1;
    /* for native_service: a car stream was set up in this boot (another nbt_decoder would need a reboot) */
    truncate_or_create_marker("decoder.streamed");
    decoder_say("video: stream %dx%d (buffers %dx%d) at %d fps, id %d, %s (window %lu, %dx%d on the display)", w, h, w,
                out_h, g_opt.fps, STREAM_ID, decoder ? "decoded by the car" : "pictures from the CPU", g_car.window,
                g_opt.width, g_opt.height);
}

/* the stream, sized like the first picture: decoder 0 = pictures from VideoFrame, DECODER_H264 = from VideoDecode;
 * source = part shown, destination = place in the buffers (both 0 = whole picture), out_h = buffer height */
int car_stream_with(int w, int h, uint32_t decoder, uint32_t surfaces, const struct rect* source,
                           const struct rect* destination, int out_h)
{
    for (int i = 0; i < 32; ++i)
        g_callback_methods[i] = (void*)callback_nothing;
    static uint8_t decoder_conf[32];
    void* nv = g_car.nv;
    int r = ((nv_open_fn)nv_method(nv, NV_OPEN))(nv, &g_car.stream, &g_callback, 0, decoder_conf);
    if (r < 0 || !g_car.stream) {
        decoder_say("video: VideoOpen failed 0x%08x", r);
        return -1;
    }
    const struct conf_video conf = {(uint32_t)w, (uint32_t)h, 1.0f, (float)g_opt.fps, 0, decoder, 0, 0, 0, 50000000u, 0,
                                    surfaces, STREAM_ID};
    r = ((nv_configure_fn)nv_method(nv, NV_CONFIGURE))(nv, g_car.stream, &conf);
    if (r < 0) {
        decoder_say("video: VideoConfigure failed 0x%08x", r);
        car_release(0);
        return -1;
    }
    sub_mixer(w, h, w, out_h);
    for (int i = 0; i < BUFFERS; ++i) {
        r = ((nv_buffer_fn)nv_method(nv, NV_BUFFER))(nv, &g_car.buffers[i], (uint32_t)w, (uint32_t)out_h, 0.0f, 0);
        if (r < 0) {
            decoder_say("video: VideoBufferCreate failed 0x%08x", r);
            car_release(0);
            return -1;
        }
    }
    r = ((nv_stream_fn)nv_method(nv, NV_STREAM))(nv, g_car.stream, g_car.buffers, BUFFERS);
    if (r < 0) {
        decoder_say("video: VideoStreamCreate failed 0x%08x", r);
        car_release(0);
        return -1;
    }
    const struct rect all = {0, 0, (uint32_t)w, (uint32_t)h};
    ((nv_rect_fn)nv_method(nv, NV_SOURCE))(nv, g_car.stream, source ? source : &all);
    ((nv_rect_fn)nv_method(nv, NV_DEST))(nv, g_car.stream, destination ? destination : &all);
    car_stream_ready(w, h, decoder, out_h);
    panel_open();
    return 0;
}

int car_stream(int w, int h) { return car_stream_with(w, h, 0, SURFACES, 0, 0, h); }

/* the stream, its buffers and the decoder handed back: the stream lives in the window server and does not end with
 * the process, so a second stream with the same id showed garbage (see README.md, Car video library) */
static void car_release(int streamed)
{
    void* nv = g_car.nv;
    int r1 = 0, r2 = 0, r3 = 0;
    if (streamed)
        r1 = ((nv_handle_fn)nv_method(nv, NV_STREAM_DESTROY))(nv, g_car.stream);
    for (int i = 0; i < BUFFERS; ++i)
        if (g_car.buffers[i]) {
            const int r = ((nv_handle_fn)nv_method(nv, NV_BUFFER_DESTROY))(nv, g_car.buffers[i]);
            if (r < 0)
                r2 = r;
            g_car.buffers[i] = 0;
        }
    if (g_car.stream)
        r3 = ((nv_handle_fn)nv_method(nv, NV_CLOSE))(nv, g_car.stream);
    g_car.stream = 0;
    g_car.ready = 0;
    decoder_say("video: stream closed (stream 0x%08x, buffers 0x%08x, close 0x%08x)", r1, r2, r3);
}

pthread_t g_display;
int g_display_started;

/* before the program ends: the display thread stopped, the window hidden, the stream closed */
void car_close(void)
{
    g_quit = 1;
    if (g_display_started) {
        pthread_mutex_lock(&g_box.lock);
        pthread_cond_broadcast(&g_box.posted);
        pthread_mutex_unlock(&g_box.lock);
        pthread_join(g_display, 0);
        g_display_started = 0;
    }
    if (!g_car.ready)
        return;
    window_set(0);
    car_release(1);
}
