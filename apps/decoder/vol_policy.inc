/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Valentin Radu. GNU GPL version 3 with the additional permission in NOTICE.md (GPLv3 parts). */

/* part of nbt_decoder.c's single translation unit: drawing the volume popup and when it shows */

/* the popup without its fill (alpha << 4 | index): only when the speaker or the name changes, because corners,
 * outline, speaker and name take some 20 ms on the car's processor */
static uint8_t g_vol_base[VOL_W * VOL_H];
static int g_vol_base_muted = -1, g_vol_base_type = -1;

static void vol_base(int muted, int type)
{
    const int by = VOL_BAR_Y, iy = VOL_BAR_Y + (VOL_BAR_H - VOL_ICON_H) / 2;
    vol_text(type == 1 ? "Entertainment" : type == 2 ? "Telephone call" : "Volume", VOL_BAR_X, VOL_TEXT_TOP);
    for (int row = 0; row < VOL_H; ++row)
        for (int col = 0; col < VOL_W; ++col) {
            const int cover = vol_cover(col, row, 0), inner = vol_cover(col, row, 1);
            int index, alpha;
            {   /* the panel and its 1 px outline over it, as the box's (sub_box): the outline at least as opaque as
                 * the panel, half way to opaque, a quarter of the way to white (VOL_LIGHT) */
                const double a = VOL_ALPHA / 15.0, ola = (1 + a) / 2;
                const double w = cover > 0 && cover > inner ? (double)(cover - inner) / cover : 0;
                const double oa = ola * w, na = oa + a * (1 - oa);
                index = na > 0 && oa / na >= 0.5 ? VOL_LIGHT : VOL_DARK;
                alpha = (int)(na * 15 + 0.5);
            }
            const int bx = col - VOL_BAR_X, bry = row - by;
            if (bx >= 0 && bx < VOL_BAR_W && bry >= 0 && bry < VOL_BAR_H) {   /* the bar */
                alpha = 15;
                if (bx == 0 || bx == VOL_BAR_W - 1 || bry == 0 || bry == VOL_BAR_H - 1)
                    index = VOL_EDGE;
                else
                    index = VOL_TRACK;
            }
            const int ix = col - VOL_ICON_X, iry = row - iy;
            if (ix >= -2 && ix < VOL_ICON_W + 2 && iry >= -2 && iry < VOL_ICON_H + 2 &&
                vol_speaker(ix + 0.5, iry + 0.5, muted)) {
                index = VOL_PALE;
                alpha = 15;
            }
            /* the name: its coverage in the popup's own colours, darkest to lightest (no colour in between) */
            const unsigned tc = g_vol_text[row * VOL_W + col];
            if (tc >= 40) {
                index = tc < 110 ? VOL_LIGHT : tc < 190 ? VOL_EDGE : VOL_PALE;
                alpha = 15;
            }
            alpha = alpha * cover / 16;
            g_vol_base[row * VOL_W + col] = alpha ? (uint8_t)(alpha << 4 | index) : 0;
        }
    g_vol_base_muted = muted;
    g_vol_base_type = type;
}

/* the popup for level / max into g_vol_px: the base, then the fill (cream, its top and bottom rows and its end
 * paler; the end fades in, dithered) */
static void vol_draw(int level, int max, int muted, int type)
{
    static const unsigned char bayer[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};
    if (muted != g_vol_base_muted || type != g_vol_base_type)
        vol_base(muted, type);
    memcpy(g_vol_px, g_vol_base, sizeof(g_vol_px));
    const int inner = VOL_BAR_W - 4;   /* outline and a 1 px gap on each side */
    const int fill = max > 0 ? (int)((double)inner * (level < 0 ? 0 : level > max ? max : level) / max + 0.5) : 0;
    for (int bry = 2; bry < VOL_BAR_H - 2; ++bry) {
        const int row = VOL_BAR_Y + bry;
        for (int bx = 2; bx < 2 + fill; ++bx) {
            const int col = VOL_BAR_X + bx, end = 2 + fill - bx;   /* 1 = the last column */
            const int glow = end <= VOL_GLOW && bayer[row & 3][col & 3] * VOL_GLOW >= (end - 1) * 16;
            const int index = bry == 2 || bry == VOL_BAR_H - 3 || end <= 2 || glow ? VOL_PALE : VOL_CREAM;
            g_vol_px[row * VOL_W + col] = (uint8_t)(15 << 4 | index);
        }
    }
}

/* every window policy round: a new line in VOL_FILE shows the popup, VOL_SHOW_MS after the last one it goes */
static void vol_policy(long long now)
{
    if (g_vol.off)
        return;
    if (now >= g_vol.read_at) {
        g_vol.read_at = now + VOL_POLL_MS;
        char line[64] = "";
        long seq;
        int level, max, muted = 0, type = 1;
        FILE* f = fopen(VOL_FILE, "r");
        if (f) {
            if (!fgets(line, sizeof(line), f))
                line[0] = 0;
            fclose(f);
        } else if (g_vol.seq == -1) {
            /* no volume file yet at startup: the first volume change (seq 1) shows the popup */
            g_vol.seq = 0;
        }
        if (sscanf(line, "%ld %d %d %d %d", &seq, &level, &max, &muted, &type) >= 3 && seq != g_vol.seq) {
            const int first = g_vol.seq == -1;
            g_vol.seq = seq;
            if (!first && g_win.shown == 1) {
                if (g_vol.shown++ < 20)
                    decoder_say("volume: %d of %d%s", level, max, muted ? ", muted" : "");
                if (!g_sub.vol_in || g_vol.fade || level != g_vol.level || max != g_vol.max ||
                    muted != g_vol.muted || type != g_vol.type) {
                    vol_draw(level, max, muted, type);
                    sub_put(vol_x(), vol_y(), VOL_W, VOL_H, g_vol_px);
                    if (g_notice_started)
                        notice_on_top();
                }
                g_vol.level = level;
                g_vol.max = max;
                g_vol.muted = muted;
                g_vol.type = type;
                g_vol.until = now + VOL_SHOW_MS;
                g_vol.fade = 0;
                g_sub.vol_in = 1;
            }
        }
    }
    if (g_sub.vol_in && now >= g_vol.until + VOL_FADE_MS) {
        sub_put(vol_x(), vol_y(), VOL_W, VOL_H, 0);
        g_sub.vol_in = 0;
        g_vol.fade = 0;
        if (g_notice_started)
            notice_on_top();
    } else if (g_sub.vol_in && now >= g_vol.until) {   /* fading: each step its alpha scaled down */
        const int step = 1 + (int)((now - g_vol.until) * VOL_FADE_STEPS / VOL_FADE_MS);   /* 1 .. VOL_FADE_STEPS */
        if (step != g_vol.fade && step < VOL_FADE_STEPS) {
            g_vol.fade = step;
            const int keep = VOL_FADE_STEPS - step;
            for (int i = 0; i < VOL_W * VOL_H; ++i) {
                const int a = (g_vol_px[i] >> 4) * keep / VOL_FADE_STEPS;
                g_vol_faded[i] = a ? (uint8_t)(a << 4 | (g_vol_px[i] & 15)) : 0;
            }
            sub_put(vol_x(), vol_y(), VOL_W, VOL_H, g_vol_faded);
            if (g_notice_started)
                notice_on_top();
        }
    }
}
