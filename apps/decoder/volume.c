/* the volume popup drawn */
#include <stdint.h>
#include "apps/decoder/panel.h"
#include "apps/decoder/overlay.h"

uint8_t g_vol_faded[VOL_W * VOL_H];
uint8_t g_vol_px[VOL_W * VOL_H];
uint8_t g_vol_text[VOL_W * VOL_H];   /* the name's coverage */

/* centred, its middle at 2/3 of the height; clear of the navigation bar (g_lay). "Alternative overlay position"
 * leaves it alone (only the trip box moves). */
int vol_x(void)
{
    const int x = (g_sub.fw - VOL_W) / 2;
    if (!g_lay.right && x < g_lay.bar)
        return g_lay.bar;
    if (g_lay.right && x + VOL_W > g_sub.fw - g_lay.bar)
        return g_sub.fw - g_lay.bar - VOL_W;
    return x;
}

int vol_y(void)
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

/* the popup without its fill (alpha << 4 | index): only when the speaker or the name changes, because corners,
 * outline, speaker and name take some 20 ms on the car's processor */
uint8_t g_vol_base[VOL_W * VOL_H];
int g_vol_base_muted = -1, g_vol_base_type = -1;
void vol_base(int muted, int type)
{
    const int by = VOL_BAR_Y, iy = VOL_BAR_Y + (VOL_BAR_H - VOL_ICON_H) / 2;
    vol_text(type == 1 ? "Entertainment" : type == 2 ? "Telephone call" : "Volume", VOL_BAR_X, VOL_TEXT_TOP);
    for (int row = 0; row < VOL_H; ++row)
        for (int col = 0; col < VOL_W; ++col) {
            const int cover = round_cover(col, row, VOL_W, VOL_H, VOL_RADIUS, 0);
            const int inner = round_cover(col, row, VOL_W, VOL_H, VOL_RADIUS, 1);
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
