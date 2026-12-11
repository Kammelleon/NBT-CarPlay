/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Valentin Radu. GNU GPL version 3 with the additional permission in NOTICE.md (GPLv3 parts). */

/* the car's video and window libraries, and showing or hiding the window */
#include <dlfcn.h>
#include <stdint.h>
#include "apps/decoder/base.h"
#include "apps/decoder/options.h"
#include "apps/decoder/car.h"
#include "apps/decoder/notice_ui.h"

struct car_video g_car;

int car_open(void)
{
    void* lib = dlopen("libnmsdk.so", RTLD_NOW | RTLD_GLOBAL);
    void* (*get)(void) = lib ? (void* (*)(void))dlsym(lib, "_ZN8INvVideo10GetNvVideoEv") : 0;
    g_car.lib = lib;
    g_car.nv = get ? get() : 0;
    if (!g_car.nv) {
        decoder_say("video: libnmsdk.so not usable (%s)", lib ? "no INvVideo" : dlerror());
        return -1;
    }
    const int r = ((nv_init_fn)nv_method(g_car.nv, NV_INIT))(g_car.nv);
    if (r < 0) {
        decoder_say("video: Init failed 0x%08x", r);
        return -1;
    }

    void* wal = dlopen("/opt/sys/lib/libwal_nvidia.so", RTLD_NOW | RTLD_GLOBAL);
    if (!wal)
        wal = dlopen("libwal_nvidia.so", RTLD_NOW | RTLD_GLOBAL);
    wal_create_fn create = wal ? (wal_create_fn)dlsym(wal, "_ZN3wal15WalHmiInterface9createPtrEv") : 0;
    if (create) {
        g_car.place = (wal_place_fn)dlsym(wal, "_ZN3wal15WalHmiInterface24setWindowPositionAndSizeEmmmmm");
        g_car.order = (wal_order_fn)dlsym(wal, "_ZN3wal15WalHmiInterface9setZOrderEPKNS0_12OrderTypeDefEm");
        g_car.visible = (wal_visible_fn)dlsym(wal, "_ZN3wal15WalHmiInterface10setVisibleEmb");
        if (notice_check()) {
            g_car.viewport = (wal_viewport_fn)dlsym(wal, "_ZN3wal15WalHmiInterface11setViewportEmmmmm");
            g_car.unview = (wal_unview_fn)dlsym(wal, "_ZN3wal15WalHmiInterface13resetViewportEm");
            if (!g_car.viewport || !g_car.unview) {
                g_car.viewport = 0;
                decoder_say(
                    "window: no setViewport / resetViewport in libwal_nvidia.so: the notice only over the phone's "
                    "picture");
            }
        }
        if (g_car.place && g_car.order && g_car.visible)
            g_car.wal = create();
    }
    if (!g_car.wal)
        decoder_say("window: libwal_nvidia.so not usable, the picture cannot be shown");
    g_car.window = (unsigned long)(LAYER_VIDEO + STREAM_ID);
    return 0;
}

void window_set(int show)
{
    if (!g_car.wal)
        return;
    if (show) {
        /* OrderTypeDef (libwal_nvidia setZOrder): window id, then the z value as 16 bits, sent to WalServer; z is
         * 64, because z 0 has side effects in WalServer */
        const struct { uint32_t id; uint16_t z, pad; } order = {(uint32_t)g_car.window, 64, 0};
        g_car.place(g_car.wal, g_car.window, 0, 0, (unsigned long)g_opt.width, (unsigned long)g_opt.height);
        g_car.order(g_car.wal, &order, 1);
    }
    g_car.visible(g_car.wal, g_car.window, show);
}
