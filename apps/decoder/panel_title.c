/* the info box's title line and the short-term average speed */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include "core/contract/ram3_car.h"
#include "apps/decoder/base.h"
#include "apps/decoder/panel.h"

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

/* the cluster's overlay menu shows it (nbt_knob) */
static void panel_avg_now(double km, double secs)
{
    char now_txt[24];
    FILE* nf;
    if (secs >= 1)
        snprintf(now_txt, sizeof(now_txt), "%.1f\n", km / secs * 3600.0);
    else
        strcpy(now_txt, "--\n");
    if ((nf = fopen(RAM3_AVGSPEED_NOW, "w")) != NULL) {
        fputs(now_txt, nf);
        fclose(nf);
    }
}

/* title line: "Trip computer" and a rule from after it to the right padding, a little dimmer than the text */
void panel_title_line(const char* cds, int paged, int L, int R)
{
    /* short-term average speed: the avgspeed file holds its start time, speedActual (CDS, km/h) is integrated
     * once a second from there (see README.md, Info overlay) */
    char avg[40] = "";
    {
        static char started[32];
        static double km, secs;
        static long long last;
        char mark[32];
        if (panel_read(RAM3_AVGSPEED, mark, sizeof(mark))) {
            const long long now = now_ms();
            double speed;
            if (strcmp(mark, started)) {   /* a new start */
                snprintf(started, sizeof(started), "%s", mark);
                km = secs = 0;
            } else if (now - last > 0 && now - last < 5000) {
                const double dt = (now - last) / 1000.0;
                secs += dt;
                if (cds_value(cds, "driving.speedActual", "speedActual", &speed) && speed > 0)
                    km += speed * dt / 3600.0;
            }
            last = now;
            if (secs >= 1)
                snprintf(avg, sizeof(avg), I_GAUGE "%.1f km/h", km / secs * 3600.0);
            else
                strcpy(avg, I_GAUGE "-- km/h");
            panel_avg_now(km, secs);
        } else {
            if (started[0])
                unlink(RAM3_AVGSPEED_NOW);
            started[0] = 0;
        }
    }
    const char* const title = !paged ? "Trip computer" : g_panel.page == 2 ? "Vehicle" : "Trip";
    panel_text_at(title, R, PANEL_PAD_Y, 0);
    if (avg[0])
        panel_text_at(avg, L, PANEL_PAD_Y, 2);
    const int x0 = R + panel_width(title) + 10, y = PANEL_PAD_Y + PANEL_FONT_ASCENT - 7;
    int x1 = avg[0] ? L - panel_width(avg) - 10 : L;
    if (paged && g_panel.pages == 2 && !avg[0]) {   /* the page dots, right-aligned, centred on the rule */
        panel_dot(L - 4 - 16, y + 1, 4, g_panel.page == 2 ? 50 : 100);
        panel_dot(L - 4, y + 1, 4, g_panel.page == 2 ? 100 : 50);
        x1 = L - 24 - 10;
    }
    for (int row = y; row < y + 2; ++row)
        for (int col = x0; col < x1; ++col)
            g_panel.draw[row * g_panel.w + col] = (uint8_t)(PANEL_BG + (PANEL_FG - PANEL_BG) * 6 / 10);
}
