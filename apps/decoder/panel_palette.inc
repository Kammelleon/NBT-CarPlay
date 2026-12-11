/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Valentin Radu. GNU GPL version 3 with the additional permission in NOTICE.md (GPLv3 parts). */

/* part of nbt_decoder.c's single translation unit: the palette, the box's pixels and its size and place */

/* OnSubPicturePalette truncates without clamping; the search keeps each channel in range */
static void sub_ycrcb(double r, double g, double b, uint8_t out[3])
{
    const double k = 1 + 0.391 / 2.018 + 0.813 / 1.596;
    const double l = (g + 0.391 * b / 2.018 + 0.813 * r / 1.596) / k;
    const int y0 = (int)(l / 1.164 + 16.5), v0 = (int)((r - l) / 1.596 + 128.5), u0 = (int)((b - l) / 2.018 + 128.5);
    double best = 1e30;
    out[0] = 16;
    out[1] = out[2] = 128;
    for (int y = y0 - 2; y <= y0 + 2; ++y)
        for (int v = v0 - 2; v <= v0 + 2; ++v)
            for (int u = u0 - 2; u <= u0 + 2; ++u) {
                if (y < 0 || y > 255 || v < 0 || v > 255 || u < 0 || u > 255)
                    continue;
                const double ly = 1.164 * (y - 16), R = 1.596 * (v - 128) + ly,
                             G = -0.391 * (u - 128) + ly + -0.813 * (v - 128), B = 2.018 * (u - 128) + ly;
                if (R < 0 || R >= 256 || G < 0 || G >= 256 || B < 0 || B >= 256)
                    continue;
                const double e = ((int)R - r) * ((int)R - r) + ((int)G - g) * ((int)G - g) +
                                 ((int)B - b) * ((int)B - b);
                if (e < best) {
                    best = e;
                    out[0] = (uint8_t)y;
                    out[1] = (uint8_t)v;
                    out[2] = (uint8_t)u;
                }
            }
}

static void sub_palette_make(uint8_t palette[48])
{
    const unsigned luma = (299 * g_bg_r + 587 * g_bg_g + 114 * g_bg_b) / 1000;
    const double fg = luma > 128 ? 0 : 255, n = SUB_BOX_STEPS - 1;
    sub_ycrcb(0, 0, 0, palette);
    for (int k = 0; k < SUB_BOX_STEPS; ++k)
        sub_ycrcb(g_bg_r + (fg - g_bg_r) * k / n, g_bg_g + (fg - g_bg_g) * k / n, g_bg_b + (fg - g_bg_b) * k / n,
                  palette + 3 * (SUB_BOX_FIRST + k));
    for (int k = 0; k < 6; ++k)
        sub_ycrcb(g_vol_rgb[k][0], g_vol_rgb[k][1], g_vol_rgb[k][2], palette + 3 * (VOL_DARK + k));
    if (g_notice_colour) {
        /* the indexed surface reads the palette with red and blue reversed */
        const unsigned char* const text = g_notice_rgb[g_notice_colour];
        sub_ycrcb(text[2], text[1], text[0], palette + 3 * NOTICE_TEXT);
    }
}

/* the drawn box as palette index and alpha: background, outline, text, then rounded corners (see README.md, Info
 * overlay) */
static void sub_box(void)
{
    const double bga = g_bg_a / 255.0, ola = (1 + bga) / 2;
    const int W = g_panel.w, H = g_panel.h;
    for (int i = 0; i < W * H; ++i) {
        const int row = i / W, col = i % W;
        const int src = ((g_sub.flip & 1) ? H - 1 - row : row) * W + ((g_sub.flip & 2) ? W - 1 - col : col);
        const int d = g_panel.draw[src] - PANEL_BG;
        const double t = d <= 0 ? 0 : d >= PANEL_FG - PANEL_BG ? 1 : (double)d / (PANEL_FG - PANEL_BG);
        const double outer = g_corner[src] / 255.0, inner = g_inner[src] / 255.0;
        const double w = outer > 0 && outer > inner ? (outer - inner) / outer : 0;   /* the outline's share */
        double s = 0, a = bga;
        if (w > 0) {   /* outline over the background */
            const double oa = ola * w, na = oa + a * (1 - oa);
            s = na > 0 ? (0.25 * oa + s * a * (1 - oa)) / na : 0;
            a = na;
        }
        if (t > 0) {   /* text over both */
            const double na = t + a * (1 - t);
            s = na > 0 ? (t + s * a * (1 - t)) / na : 0;
            a = na;
        }
        const int alpha = (int)(a * outer * 15 + 0.5), index = SUB_BOX_FIRST + (int)(s * (SUB_BOX_STEPS - 1) + 0.5);
        g_sub.box[i] = alpha ? (uint8_t)(alpha << 4 | index) : 0;
    }
}

int panel_possible(int w, int out_h)
{
    return g_opt.width >= PANEL_X + PANEL_W && w == g_opt.width && out_h == g_opt.height;
}

/* the box's size and place from decoder.panelsize (read again every second by panel_policy): "full" = the full box,
 * anything else = small (two pages); the old "trip" / "car" (one page each) are still understood */
static char g_panel_size[16];

static void panel_geometry(void)
{
    panel_read(RT_DIR "/decoder.panelsize", g_panel_size, sizeof(g_panel_size));
    const char* const size = g_panel_size;
    const int trip = !strncmp(size, "trip", 4), car = !strncmp(size, "car", 3);
    const int small = !trip && !car && strncmp(size, "full", 4) != 0;   /* the default */
    g_panel.paged = small || trip || car;
    g_panel.pages = small ? 2 : 1;
    g_panel.page = car ? 2 : small && access(PANEL_PAGE2_FILE, F_OK) == 0 ? 2 : 1;
    g_panel.w = g_panel.paged ? PANEL_PAGED_W : PANEL_W;
    g_panel.h = g_panel.paged ? PANEL_PAGED_H : PANEL_H;
    {   /* clear of the navigation bar (g_lay); decoder.panelx / decoder.panely win when they exist */
        const int fw = g_opt.width, edge = fw - (PANEL_X + PANEL_W);   /* 21 px from the right edge, as always */
        int x = g_lay.left ? edge : PANEL_X + PANEL_W - g_panel.w, y = PANEL_Y;
        if (g_lay.left != g_lay.right) {   /* the bar runs down the chosen side: next to it, partly into its width */
            const int in = g_lay.bar > ALT_TRIP_INTO_BAR ? g_lay.bar - ALT_TRIP_INTO_BAR : 0;
            x = g_lay.left ? in : fw - in - g_panel.w;
            y = PANEL_Y + ALT_TRIP_DROP;
        }
        g_sub.x = (int)decoder_read_number(RT_DIR "/decoder.panelx", x);
        g_sub.y = (int)decoder_read_number(RT_DIR "/decoder.panely", y);
    }
    corner_mask();
}
