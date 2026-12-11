/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Valentin Radu. GNU GPL version 3 with the additional permission in NOTICE.md (GPLv3 parts). */

/* libnmsdk's subpicture: the frame, its palette entries and its upload */
#include <stdint.h>
#include "apps/decoder/base.h"
#include "apps/decoder/car.h"
#include "apps/decoder/panel.h"
#include "apps/decoder/overlay.h"

struct subpicture_state g_sub;

void panel_reset_for_reconfigure(void)
{
    if (g_sub.live) {
        const int r = ((nv_sub_abort_fn)nv_method(g_car.nv, NV_SUB_ABORT))(g_car.nv, g_car.stream);
        decoder_say("panel: aborting subpicture for reconfigure (0x%08x)", r);
    }
    g_sub.stream = 0;
    g_sub.live = 0;
    g_sub_live = 0;
    g_panel.ok = 0;
    g_panel.shown = 0;
}

/* a w x h block of the frame at x, y: from src (rows of w), or cleared (src 0); clipped to the frame */
void sub_put(int x, int y, int w, int h, const uint8_t* src)
{
    for (int row = 0; row < h; ++row) {
        const int fy = y + row;
        if (fy < 0 || fy >= g_sub.fh)
            continue;
        for (int col = 0; col < w; ++col) {
            const int fx = x + col;
            if (fx >= 0 && fx < g_sub.fw)
                g_sub.frame[(size_t)fy * g_sub.fw + fx] = src ? src[row * w + col] : 0;
        }
    }
    g_sub.upload = 1;
}

/* the frame into the mixer: uploaded while anything is in it (the first upload after an abort also puts it back into
 * the mixer), taken out of the mixer (SubPictureAbort) when nothing is */
void sub_commit(void)
{
    if (!g_sub.upload)
        return;
    g_sub.upload = 0;
    if (!g_sub.box_in && !g_sub.vol_in && !g_sub.fps_in && !g_sub.notice_in) {
        if (g_sub.live) {
            g_sub.live = g_sub_live = 0;
            const int r = ((nv_sub_abort_fn)nv_method(g_car.nv, NV_SUB_ABORT))(g_car.nv, g_car.stream);
            decoder_say("panel: nothing to show, out of the picture (SubPictureAbort 0x%08x)", r);
        }
        return;
    }
    const long long t0 = decoder_now_ms();
    /* shown from time 0 to the end of time: VideoRenderFrame blends it while start <= now <= end */
    const int r = ((nv_sub_frame_fn)nv_method(g_car.nv, NV_SUB_FRAME))(g_car.nv, g_car.stream, 0, g_sub.frame, 0,
                                                                       UINT64_MAX, 0);
    const long long dt = decoder_now_ms() - t0;
    if (r < 0 || dt > 200)
        decoder_say("panel: SubPictureFrame 0x%08x after %lld ms", r, dt);
    if (r < 0)
        return;
    if (!g_sub.live)
        decoder_say("panel: in the picture (subpicture flag %d)", *((const uint8_t*)g_car.stream + SUB_FLAG_AT));
    g_sub.live = g_sub_live = 1;
}
