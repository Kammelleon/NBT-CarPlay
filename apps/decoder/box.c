/* the info box's place and shape, in and out of the subpicture */
#include <stdint.h>
#include <string.h>
#include <unistd.h>
#include "apps/decoder/base.h"
#include "apps/decoder/options.h"
#include "apps/decoder/panel.h"
#include "apps/decoder/overlay.h"

/* coverage (of 16, 4 x 4 samples) of a w x h rectangle with corners of radius r, inset px inside it */
int round_cover(int col, int row, int w, int h, double r0, double inset)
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

/* coverage of the box with rounded corners (PANEL_RADIUS), and of the same shape 1 px inside it; the difference is
 * the 1 px outline; 4 x 4 samples per pixel */
static uint8_t g_corner[PANEL_W * PANEL_H_MAX], g_inner[PANEL_W * PANEL_H_MAX];
static void corner_mask(void)
{
    for (int row = 0; row < g_panel.h; ++row)
        for (int col = 0; col < g_panel.w; ++col) {
            g_corner[row * g_panel.w + col] =
                (uint8_t)(round_cover(col, row, g_panel.w, g_panel.h, PANEL_RADIUS, 0) * 255 / 16);
            g_inner[row * g_panel.w + col] =
                (uint8_t)(round_cover(col, row, g_panel.w, g_panel.h, PANEL_RADIUS, 1) * 255 / 16);
        }
}

struct overlay_layout g_lay = {0, CP_NAVBAR_W, 0};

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

/* the box's size and place from decoder.panelsize (read again every second by panel_policy): "full" = the full box,
 * anything else = small (two pages); the old "trip" / "car" (one page each) are still understood */
char g_panel_size[16];
void panel_geometry(void)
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
        g_sub.x = (int)read_number(RT_DIR "/decoder.panelx", x);
        g_sub.y = (int)read_number(RT_DIR "/decoder.panely", y);
    }
    corner_mask();
}

/* the box into the frame if its picture changed */
void box_put(void)
{
    sub_box();
    const size_t n = (size_t)g_panel.w * g_panel.h;
    if (g_sub.box_in && !memcmp(g_sub.box, g_sub.last, n))
        return;
    memcpy(g_sub.last, g_sub.box, n);
    sub_put(g_sub.x, g_sub.y, g_panel.w, g_panel.h, g_sub.box);
    if (!g_sub.box_in)
        say("panel: box shown");
    g_sub.box_in = 1;
    g_panel.shown = 1;
}

void box_take(void)
{
    if (!g_sub.box_in)
        return;
    sub_put(g_sub.x, g_sub.y, g_panel.w, g_panel.h, 0);
    g_sub.box_in = 0;
    g_panel.shown = 0;
    say("panel: box hidden");
}
