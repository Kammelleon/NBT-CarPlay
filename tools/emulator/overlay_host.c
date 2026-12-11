/* SPDX-License-Identifier: GPL-3.0-only
 * composite the guest overlay onto the host renderer's frames */

/* Copyright (C) 2026 Valentin Radu */
#include "glh.h"
#include <stdlib.h>

static struct {
    int visible, x, y, w, h;
    uint8_t *px;                /* top-down RGBA, straight alpha */
    size_t px_cap;
    uint8_t *clean;             /* bottom-up RGBA before compositing */
    size_t clean_cap;
    int fw, fh, have_clean;
    uint8_t *scratch;
    size_t scratch_cap;
    unsigned records;
} O;

int glh_overlay_validate(const uint8_t *p, uint32_t len)
{
    if (len < 24) return 0;
    uint32_t w = rd_u32(p + 16), h = rd_u32(p + 20);
    if (w > 4096 || h > 4096) return 0;
    return 24ull + (unsigned long long)w * h * 4ull == (unsigned long long)len;
}

static void compose(uint8_t *rgba, int fw, int fh)
{
    if (!O.visible || O.w <= 0 || O.h <= 0) return;
    for (int r = 0; r < O.h; r++) {
        int sy = O.y + r;
        if (sy < 0 || sy >= fh) continue;
        uint8_t *dst = rgba + (size_t)(fh - 1 - sy) * (size_t)fw * 4;
        const uint8_t *src = O.px + (size_t)r * (size_t)O.w * 4;
        for (int c = 0; c < O.w; c++) {
            int sx = O.x + c;
            unsigned a = src[c * 4 + 3];
            if (sx < 0 || sx >= fw || !a) continue;
            uint8_t *d = dst + (size_t)sx * 4;
            for (int k = 0; k < 3; k++) d[k] = (uint8_t)((src[c * 4 + k] * a + d[k] * (255u - a) + 127u) / 255u);
        }
    }
}

static int reserve(uint8_t **buf, size_t *cap, size_t need)
{
    if (*cap >= need) return 1;
    uint8_t *nb = (uint8_t *)realloc(*buf, need);
    if (!nb) return 0;
    *buf = nb;
    *cap = need;
    return 1;
}

void glh_overlay_frame(uint8_t **pixels, int w, int h, const char *path)
{
    size_t n = (size_t)w * (size_t)h * 4;
    if (reserve(&O.clean, &O.clean_cap, n)) {
        memcpy(O.clean, *pixels, n);
        O.fw = w;
        O.fh = h;
        O.have_clean = 1;
    }
    compose(*pixels, w, h);
    glh_publish_async(pixels, w, h, path);
}

void glh_overlay_record(const uint8_t *p, uint32_t len, const char *path)
{
    int was = O.visible;
    O.visible = rd_u32(p + 4) != 0;
    O.x = rd_i32(p + 8);
    O.y = rd_i32(p + 12);
    O.w = (int)rd_u32(p + 16);
    O.h = (int)rd_u32(p + 20);
    size_t n = (size_t)O.w * (size_t)O.h * 4;
    if (!reserve(&O.px, &O.px_cap, n)) { O.visible = 0; return; }
    memcpy(O.px, p + 24, n);
    if (++O.records <= 3 || was != O.visible)
        glh_log("glhost: overlay seq=%u visible=%d %dx%d at %d,%d", rd_u32(p), O.visible, O.w, O.h, O.x, O.y);
    if (!O.have_clean || !path) return;
    size_t fn = (size_t)O.fw * (size_t)O.fh * 4;
    if (!reserve(&O.scratch, &O.scratch_cap, fn)) return;
    memcpy(O.scratch, O.clean, fn);
    compose(O.scratch, O.fw, O.fh);
    glh_publish_async(&O.scratch, O.fw, O.fh, path);
    O.scratch_cap = fn;   /* a returned buffer holds one frame */
}
