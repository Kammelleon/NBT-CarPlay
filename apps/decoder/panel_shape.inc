/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Valentin Radu. GNU GPL version 3 with the additional permission in NOTICE.md (GPLv3 parts). */

/* part of nbt_decoder.c's single translation unit: the box's shape, colours and the overlays' state */

/* coverage of the box with rounded corners (PANEL_RADIUS), and of the same shape 1 px inside it; the difference is
 * the 1 px outline; 4 x 4 samples per pixel */
static uint8_t g_corner[PANEL_W * PANEL_H_MAX], g_inner[PANEL_W * PANEL_H_MAX];

static int shape_samples(int col, int row, double inset)
{
    int in = 0;
    const double r = PANEL_RADIUS - inset;
    for (int sy = 0; sy < 4; ++sy)
        for (int sx = 0; sx < 4; ++sx) {
            const double x = col + (sx + 0.5) / 4, y = row + (sy + 0.5) / 4;
            const int W = g_panel.w, H = g_panel.h;
            if (x < inset || y < inset || x > W - inset || y > H - inset)
                continue;
            const double cx = x < PANEL_RADIUS ? PANEL_RADIUS : x > W - PANEL_RADIUS ? W - PANEL_RADIUS : x;
            const double cy = y < PANEL_RADIUS ? PANEL_RADIUS : y > H - PANEL_RADIUS ? H - PANEL_RADIUS : y;
            in += (x - cx) * (x - cx) + (y - cy) * (y - cy) <= r * r;
        }
    return in;
}
static void corner_mask(void)
{
    for (int row = 0; row < g_panel.h; ++row)
        for (int col = 0; col < g_panel.w; ++col) {
            g_corner[row * g_panel.w + col] = (uint8_t)(shape_samples(col, row, 0) * 255 / 16);
            g_inner[row * g_panel.w + col] = (uint8_t)(shape_samples(col, row, 1) * 255 / 16);
        }
}

/* background colour and opacity: decoder.panelbg, hex RRGGBBAA (default 000000B4), read when a stream is set up;
 * text colour and outline follow from it (see README.md, Info overlay) */
static unsigned g_bg_r = 0, g_bg_g = 0, g_bg_b = 0, g_bg_a = 0xB4;

static const unsigned char g_vol_rgb[6][3] = {
    {26, 29, 31},     /* VOL_DARK: the panel */
    {83, 86, 87},     /* VOL_LIGHT: the panel's 1 px outline, as the box's: a quarter of the way to white */
    {180, 190, 192},  /* VOL_EDGE: the bar's outline */
    {4, 8, 12},       /* VOL_TRACK: the bar's empty part */
    {250, 246, 196},  /* VOL_CREAM: the bar's fill */
    {252, 253, 246},  /* VOL_PALE: the fill's edges and bright end, the speaker */
};

/* the volume popup's state (vol_policy) */
struct volume_state {
    long seq;          /* the last line's number; -1 = none read yet (the first is only the starting point) */
    int level, max, muted, type;
    int fade;          /* the fade-out step in the frame, 0 = not fading */
    long long until;   /* shown until (monotonic ms), then faded out */
    long long read_at; /* the file is read at most every VOL_POLL_MS */
    int off;           /* decoder.novolume */
    unsigned shown;    /* how many times, for the log */
};
static struct volume_state g_vol = {-1, 0, 0, 0, 0, 0, 0, 0, 0, 0};

/* the frame rate overlay's state (fps_policy) */
struct fps_state {
    int on;               /* decoder.showfps */
    int value;            /* the number in the frame, -1 none */
    int w, h;             /* the resolution in the frame */
    unsigned long last;   /* g_fps_shown at the last second */
    long long at;
};
static struct fps_state g_fps = {0, -1, 0, 0, 0, 0};

/* where the overlays go (see README.md, Overlay layout) */
struct overlay_layout {
    int right;   /* the bar is on the right (right-hand drive) */
    int bar;     /* its width now (CarPlay's or Android Auto's) */
    int left;    /* the trip box on the left (decoder.altoverlay), else on the right */
};
static struct overlay_layout g_lay = {0, CP_NAVBAR_W, 0};
