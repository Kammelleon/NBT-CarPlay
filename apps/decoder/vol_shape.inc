/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Valentin Radu. GNU GPL version 3 with the additional permission in NOTICE.md (GPLv3 parts). */

/* part of nbt_decoder.c's single translation unit: the volume popup's text, place and shape */

/* the volume popup: iDrive's own is behind the phone's picture, so ours is drawn into it, 540 x 84, centred (see
 * README.md, Volume popup) */
#define VOL_FILE RAM3_VOLUME

static uint8_t g_vol_faded[VOL_W * VOL_H];
static uint8_t g_vol_px[VOL_W * VOL_H];
static uint8_t g_vol_text[VOL_W * VOL_H];   /* the name's coverage */

/* the name into g_vol_text: bold = each glyph twice, the second 1 px to the right */
static void vol_text(const char* t, int x, int top)
{
    memset(g_vol_text, 0, sizeof(g_vol_text));
    for (; *t; ++t) {
        const int g = panel_glyph((unsigned char)*t);
        const unsigned char* bits = panel_bits + panel_glyphs[g].offset;
        const int gw = panel_glyphs[g].width;
        for (int pass = 0; pass < 2; ++pass) {
            const int gx = x + panel_glyphs[g].left + pass;
            for (int row = 0; row < PANEL_FONT_HEIGHT; ++row)
                for (int col = 0; col < gw; ++col) {
                    const int px = gx + col, py = top + row;
                    if (px < 0 || px >= VOL_W || py < 0 || py >= VOL_H)
                        continue;
                    uint8_t* d = &g_vol_text[py * VOL_W + px];
                    if (bits[row * gw + col] > *d)
                        *d = bits[row * gw + col];
                }
        }
        x += panel_glyphs[g].advance;
    }
}

/* centred, its middle at 2/3 of the height; clear of the navigation bar (g_lay). "Alternative overlay position"
 * leaves it alone (only the trip box moves). */
static int vol_x(void)
{
    const int x = (g_sub.fw - VOL_W) / 2;
    if (!g_lay.right && x < g_lay.bar)
        return g_lay.bar;
    if (g_lay.right && x + VOL_W > g_sub.fw - g_lay.bar)
        return g_sub.fw - g_lay.bar - VOL_W;
    return x;
}

static int vol_y(void)
{
    return g_sub.fh * 2 / 3 - VOL_H / 2;
}

/* squared distance of the point from the segment a-b */
static double seg_dist2(double px, double py, double ax, double ay, double bx, double by)
{
    const double dx = bx - ax, dy = by - ay, l = dx * dx + dy * dy;
    double t = l > 0 ? ((px - ax) * dx + (py - ay) * dy) / l : 0;
    t = t < 0 ? 0 : t > 1 ? 1 : t;
    const double ex = ax + t * dx - px, ey = ay + t * dy - py;
    return ex * ex + ey * ey;
}

/* the speaker: a magnet (a small box) and a cone, 2 px outlines, as the stock icon; muted: a slash across */
static int vol_speaker(double x, double y, int muted)
{
    static const double pts[][2] = {{1.5, 8.5}, {7.5, 8.5}, {19.5, 1.5}, {19.5, 24.5}, {7.5, 17.5}, {1.5, 17.5}};
    const int n = (int)(sizeof(pts) / sizeof(pts[0]));
    for (int i = 0; i < n; ++i) {
        const double* a = pts[i];
        const double* b = pts[(i + 1) % n];
        if (seg_dist2(x, y, a[0], a[1], b[0], b[1]) <= 1.0)
            return 1;
    }
    if (seg_dist2(x, y, 7.5, 8.5, 7.5, 17.5) <= 1.0)   /* where the magnet meets the cone */
        return 1;
    return muted && seg_dist2(x, y, -1, 26, 22, 0) <= 1.21;
}

/* rounded corners, as the box's (shape_samples): coverage of the pixel (of 16, 4 x 4 samples) by the shape, or by
 * the same shape inset px inside it */
static int vol_cover(int col, int row, double inset)
{
    int in = 0;
    const double r = VOL_RADIUS - inset;
    for (int sy = 0; sy < 4; ++sy)
        for (int sx = 0; sx < 4; ++sx) {
            const double x = col + (sx + 0.5) / 4, y = row + (sy + 0.5) / 4;
            if (x < inset || y < inset || x > VOL_W - inset || y > VOL_H - inset)
                continue;
            const double cx = x < VOL_RADIUS ? VOL_RADIUS : x > VOL_W - VOL_RADIUS ? VOL_W - VOL_RADIUS : x;
            const double cy = y < VOL_RADIUS ? VOL_RADIUS : y > VOL_H - VOL_RADIUS ? VOL_H - VOL_RADIUS : y;
            in += (x - cx) * (x - cx) + (y - cy) * (y - cy) <= r * r;
        }
    return in;
}
