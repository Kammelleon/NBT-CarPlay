/* SPDX-License-Identifier: GPL-3.0-only */

/* stability notice composition and palette */
/* Copyright (C) 2026 Valentin Radu */

static void notice_on_top(void)
{
    if (!g_sub.notice_in)
        return;
    for (int row = 0; row < g_notice.h; ++row) {
        const int fy = g_notice.y + row;
        if (fy < 0 || fy >= g_sub.fh)
            continue;
        for (int col = 0; col < g_notice.w; ++col) {
            const int fx = g_notice.x + col;
            const uint8_t p = g_notice.px[row * g_notice.w + col];
            if (p && fx >= 0 && fx < g_sub.fw)
                g_sub.frame[(size_t)fy * g_sub.fw + fx] = p;
        }
    }
    g_sub.upload = 1;
}

static int notice_palette(int colour)
{
    if (g_notice_colour == colour)
        return 0;
    g_notice_colour = colour;
    uint8_t palette[48];
    sub_palette_make(palette);
    const int r = ((nv_sub_palette_fn)nv_method(g_car.nv, NV_SUB_PALETTE))(g_car.nv, g_car.stream, palette);
    decoder_say("notice: text %s (SubPicturePalette 0x%08x)", colour == 1 ? "red" : "green", r);
    return 1;
}

static void notice_under_again(void)
{
    if (g_sub.box_in)
        sub_put(g_sub.x, g_sub.y, g_panel.w, g_panel.h, g_sub.last);
    if (!g_sub.vol_in)
        return;
    const uint8_t* const src = g_vol.fade ? g_vol_faded : g_vol_px;
    const int x = vol_x(), y = vol_y();
    for (int row = 0; row < VOL_H; ++row) {
        const int fy = y + row;
        if (fy < 0 || fy >= g_sub.fh)
            continue;
        for (int col = 0; col < VOL_W; ++col) {
            const int fx = x + col;
            const uint8_t p = src[row * VOL_W + col];
            if (p && fx >= 0 && fx < g_sub.fw)
                g_sub.frame[(size_t)fy * g_sub.fw + fx] = p;
        }
    }
    g_sub.upload = 1;
}
