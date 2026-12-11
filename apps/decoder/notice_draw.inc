/* SPDX-License-Identifier: GPL-3.0-only */

/* stability notice panel coverage and drawing */
/* Copyright (C) 2026 Valentin Radu */

static int notice_round_cover(int col, int row, int w, int h, double r0, double inset)
{
    int in = 0;
    const double r = r0 - inset;
    for (int sy = 0; sy < 4; ++sy)
        for (int sx = 0; sx < 4; ++sx) {
            const double x = col + (sx + 0.5) / 4, y = row + (sy + 0.5) / 4;
            if (x < inset || y < inset || x > w - inset || y > h - inset)
                continue;
            const double cx = x < r0 ? r0 : x > w - r0 ? w - r0 : x;
            const double cy = y < r0 ? r0 : y > h - r0 ? h - r0 : y;
            in += (x - cx) * (x - cx) + (y - cy) * (y - cy) <= r * r;
        }
    return in;
}

static void notice_panel(int w, int h)
{
    if (g_notice.panel_w == w)
        return;
    const int reach = NOTICE_RADIUS + 1;
    for (int row = 0; row < h; ++row)
        for (int col = 0; col < w; ++col) {
            const int i = row * w + col;
            if ((col < reach || col >= w - reach) && (row < reach || row >= h - reach)) {
                g_notice.cover[i] = (uint8_t)notice_round_cover(col, row, w, h, NOTICE_RADIUS, 0);
                g_notice.inner[i] = (uint8_t)notice_round_cover(col, row, w, h, NOTICE_RADIUS, 1);
            } else {
                g_notice.cover[i] = 16;
                g_notice.inner[i] = row == 0 || col == 0 || row == h - 1 || col == w - 1 ? 0 : 16;
            }
        }
    g_notice.panel_w = w;
}

static uint8_t notice_pixel0(double c, int cover, int inner, double bga)
{
    const double ola = (1 + bga) / 2;
    const double ow = cover > 0 && cover > inner ? (double)(cover - inner) / cover : 0;
    const double oa = ola * ow, na = oa + bga * (1 - oa);
    const double a = c + na * (1 - c);
    const int index = a > 0 && c / a >= 0.5 ? NOTICE_TEXT : na > 0 && oa / na >= 0.5 ? NOTICE_EDGE : NOTICE_BG;
    const int alpha = (int)(a * 15 + 0.5) * cover / 16;
    return alpha ? (uint8_t)(alpha << 4 | index) : 0;
}

static int notice_draw_pixels(int look, int w, int h)
{
    const int n = w * h;
    notice_panel(w, h);
    if (look) {
        for (int i = 0; i < n; ++i) {
            const int c = g_notice.ink[i], cover = g_notice.cover[i], inner = g_notice.inner[i];
            if (c >= 128 && cover == 16)
                g_notice.px[i] = (uint8_t)(15 << 4 | NOTICE_TEXT);
            else {
                const uint8_t p = notice_pixel0(0, cover, inner, 1.0);
                g_notice.px[i] = (uint8_t)(15 << 4 | ((p >> 4) >= 8 ? (p & 15) : NOTICE_CORNER));
            }
        }
        return 0;
    }

    const double bga = NOTICE_ALPHA / 15.0;
    const uint8_t plain = notice_pixel0(0, 16, 16, bga);
    for (int i = 0; i < n; ++i) {
        const int c = g_notice.ink[i], cover = g_notice.cover[i], inner = g_notice.inner[i];
        g_notice.px[i] = !c && cover == 16 && inner == 16 ? plain : notice_pixel0(c / 255.0, cover, inner, bga);
    }
    return 0;
}

static int notice_draw(int look, int fw, int fh)
{
    if (!g_notice.font_h)
        return -1;
    char lines[3][64];
    const int m = g_notice.secs / 60, s = g_notice.secs % 60;
    if (g_notice.state == NOTICE_CHECKING) {
        snprintf(lines[0], sizeof(lines[0]), "Checking new version for stability (%d:%02d)...", m, s);
        snprintf(lines[1], sizeof(lines[1]), "Please do not turn off or reboot the system, lock the");
        snprintf(lines[2], sizeof(lines[2]), "vehicle, or turn off the engine, if running!");
    } else {
        snprintf(lines[0], sizeof(lines[0]), "Success. It is now safe to turn vehicle off or reboot.");
        snprintf(lines[1], sizeof(lines[1]), "This notice won't be displayed again for this version");
        snprintf(lines[2], sizeof(lines[2]), "and will automatically dismiss in %d:%02d.", m, s);
    }
    int tw = 0;
    for (int k = 0; k < 3; ++k) {
        const int lw = notice_width(lines[k]);
        tw = lw > tw ? lw : tw;
    }
    int w = (tw + 2 * NOTICE_PAD_X + 1) & ~1;
    w = w > (NOTICE_W_MAX & ~1) ? (NOTICE_W_MAX & ~1) : w;
    w = w > (fw & ~1) ? (fw & ~1) : w;
    const int h = g_notice.box_h;
    g_notice.w = w;
    g_notice.h = h;
    g_notice.x = ((fw - w) / 2) & ~1;
    g_notice.y = (fh - NOTICE_BOTTOM - h > 0 ? fh - NOTICE_BOTTOM - h : 0) & ~1;
    memset(g_notice.ink, 0, (size_t)w * h);
    for (int k = 0; k < 3; ++k)
        notice_text_at(lines[k], w / 2, NOTICE_PAD_Y + k * (g_notice.font_h + NOTICE_GAP), w);
    return notice_draw_pixels(look, w, h);
}
