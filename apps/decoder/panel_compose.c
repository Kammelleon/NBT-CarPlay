/* the info box drawn */
#include <stdio.h>
#include <string.h>
#include "core/contract/ram3_car.h"
#include "apps/decoder/panel.h"

#define TRIP_KOMBI_FILE RAM3_TRIPKOMBI
#define TRIP_CDS_FILE RAM3_TRIP

/* the summed width of the last line's four values */
static int panel_items_width(const char* const items[4])
{
    int total = 0;
    for (int i = 0; i < 4; ++i)
        total += panel_width(items[i]);
    return total;
}

/* the last line's four values spread evenly over it */
static void panel_spread(const char* const items[4], int total, int L, int R, int row_top)
{
    const int gap = (L - R - total) / 3;
    int xpos = R;
    for (int i = 0; i < 4; ++i) {
        panel_text_at(items[i], i == 3 ? L : xpos, row_top, i == 3 ? 2 : 0);
        xpos += panel_width(items[i]) + (gap > 4 ? gap : 4);
    }
}

/* line 4: outside, coolant and oil temperature, starter battery charge (CDS sensors.battery, percent, 255 = not
 * known), spread evenly over the line */
static void panel_line_temperatures(const char* cds, int paged, char pg[][40], const int top[4], int L, int R)
{
    char a[40], b[40], c[40];
    char d[40];
    double x;
    double out_value = 0;
    const int have_out_value = cds_value(cds, "sensors.temperatureExterior", "temperatureExterior", &out_value);
    x = out_value;
    if (have_out_value)
        snprintf(a, sizeof(a), I_THERMO "%.1f\xb0" "C", x);
    else
        strcpy(a, I_THERMO "--\xb0" "C");
    if (cds_value(cds, "engine.temperature", "engine", &x))
        snprintf(b, sizeof(b), I_COOLANT "%.0f\xb0", x);
    else
        strcpy(b, I_COOLANT "--\xb0");
    if (cds_value(cds, "engine.temperature", "oil", &x))
        snprintf(c, sizeof(c), I_OIL "%.0f\xb0", x);
    else
        strcpy(c, I_OIL "--\xb0");
    if (cds_value(cds, "sensors.battery", "battery", &x) && x >= 0 && x < 255)
        snprintf(d, sizeof(d), I_BATTERY "%.0f%%", x);
    else
        strcpy(d, I_BATTERY "--%");
    if (paged) {
        strcpy(pg[8], a);
        strcpy(pg[9], b);
        strcpy(pg[10], c);
        strcpy(pg[11], d);
        panel_pages(pg, top, L, R);
        g_panel.have = 1;
        return;
    }
    const char* items[4] = {a, b, c, d};
    int total = panel_items_width(items);
    if (L - R - total < 3 * 6 && have_out_value) {   /* hot engine and cold outside at 380 px: "-12°C" */
        snprintf(a, sizeof(a), I_THERMO "%.0f\xb0" "C", out_value);
        total = panel_items_width(items);
    }
    panel_spread(items, total, L, R, top[3]);
    g_panel.have = 1;
}

void panel_compose(void)
{
    char kombi[256], cds[1200];
    const int have_kombi = panel_read(TRIP_KOMBI_FILE, kombi, sizeof(kombi));
    const int have_cds = panel_read(TRIP_CDS_FILE, cds, sizeof(cds));
    if (!have_kombi && !have_cds)
        return;
    char pg[12][40];   /* paged box: the values, in the order they appear on the pages */
    const int paged = g_panel.paged;
    memset(g_panel.draw, PANEL_BG, sizeof(g_panel.draw));
    const int L = g_panel.w - PANEL_PAD_X, M = g_panel.w / 2, R = PANEL_PAD_X;
    panel_title_line(cds, paged, L, R);
    const int top[4] = {PANEL_PAD_Y + PANEL_LINE, PANEL_PAD_Y + 2 * PANEL_LINE, PANEL_PAD_Y + 3 * PANEL_LINE,
                        PANEL_PAD_Y + 4 * PANEL_LINE};
    panel_line_trip(kombi, paged, pg, top, L, M, R);
    panel_line_averages(kombi, cds, paged, pg, top, L, R);
    panel_line_fuel(cds, paged, pg, top, L, R);
    panel_line_temperatures(cds, paged, pg, top, L, R);
}
