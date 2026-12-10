/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Valentin Radu. GNU GPL version 3 with the additional permission in NOTICE.md (GPLv3 parts). */

/* part of nbt_decoder.c's single translation unit: the panel's glyphs, text and dots */

static void vol_base(int muted, int type);

#define TRIP_KOMBI_FILE RAM3_TRIPKOMBI
#define TRIP_CDS_FILE RAM3_TRIP

static int panel_glyph(unsigned char c)
{
    return c >= 32 && c <= 126 ? c - 32 : c == 0xb0 ? 95 : c >= 1 && c <= 12 ? 95 + c : '?' - 32;
}

static int panel_width(const char* t)
{
    int w = 0;
    for (; *t; ++t)
        w += panel_glyphs[panel_glyph((unsigned char)*t)].advance;
    return w;
}

/* align: 0 left at x, 1 centred on x, 2 right at x */
static void panel_text_at(const char* t, int x, int top, int align)
{
    x -= align == 1 ? panel_width(t) / 2 : align == 2 ? panel_width(t) : 0;
    for (; *t; ++t) {
        const int g = panel_glyph((unsigned char)*t);
        const unsigned char* bits = panel_bits + panel_glyphs[g].offset;
        const int gw = panel_glyphs[g].width, gx = x + panel_glyphs[g].left;
        for (int row = 0; row < PANEL_FONT_HEIGHT; ++row) {
            const int y = top + row;
            if (y < 0 || y >= g_panel.h)
                continue;
            for (int col = 0; col < gw; ++col) {
                const int px = gx + col;
                const unsigned a = bits[row * gw + col];
                if (px < 0 || px >= g_panel.w || !a)
                    continue;
                uint8_t* d = &g_panel.draw[y * g_panel.w + px];
                const unsigned v = PANEL_BG + (PANEL_FG - PANEL_BG) * a / 255;
                if (v > *d)
                    *d = (uint8_t)v;
            }
        }
        x += panel_glyphs[g].advance;
    }
}

/* a filled circle (4 x 4 samples per pixel) in the drawing, level = brightness in percent of the text's */
static void panel_dot(double cx, double cy, double r, int level)
{
    for (int y = (int)(cy - r) - 1; y <= (int)(cy + r) + 1; ++y)
        for (int x = (int)(cx - r) - 1; x <= (int)(cx + r) + 1; ++x) {
            if (y < 0 || y >= g_panel.h || x < 0 || x >= g_panel.w)
                continue;
            int in = 0;
            for (int sy = 0; sy < 4; ++sy)
                for (int sx = 0; sx < 4; ++sx) {
                    const double dx = x + (sx + 0.5) / 4 - cx, dy = y + (sy + 0.5) / 4 - cy;
                    in += dx * dx + dy * dy <= r * r;
                }
            const unsigned v = PANEL_BG + (PANEL_FG - PANEL_BG) * level / 100 * in / 16;
            uint8_t* d = &g_panel.draw[y * g_panel.w + x];
            if (v > *d)
                *d = (uint8_t)v;
        }
}

/* paged box: each page's four lines with one or two values. v = start, duration, distance, average consumption,
 * average speed, range, tank, instantaneous consumption, outside, coolant, oil, battery */
static void panel_pages(char v[12][40], const int top[4], int L, int R)
{
    static const signed char page[2][4][2] = {
        {{0, 1}, {2, -1}, {3, -1}, {4, -1}},    /* Trip */
        {{5, 6}, {7, -1}, {8, 11}, {9, 10}},    /* Car */
    };
    const int p = g_panel.page == 2;
    for (int line = 0; line < 4; ++line) {
        panel_text_at(v[(int)page[p][line][0]], R, top[line], 0);
        if (page[p][line][1] >= 0)
            panel_text_at(v[(int)page[p][line][1]], L, top[line], 2);
    }
}
