/* nbt_decoder: shows the phone's H.264 stream through the car's own video path (see README.md) */
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/select.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>
#include "core/contract/ram3_car.h"
#include "apps/decoder/base.h"
#include "apps/decoder/options.h"
#include "apps/decoder/car.h"
#include "apps/decoder/display.h"
#include "apps/decoder/window.h"
#include "apps/decoder/hw.h"
#include "apps/decoder/decode.h"
#include "apps/decoder/panel.h"
#include "apps/decoder/overlay.h"

volatile sig_atomic_t g_quit;

struct decoder_stats g_stat;

static void on_signal(int sig)
{
    (void)sig;
    g_quit = 1;
}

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

static void panel_compose(void)
{
    char kombi[256], cds[1200];
    const int have_kombi = panel_read(TRIP_KOMBI_FILE, kombi, sizeof(kombi));
    const int have_cds = panel_read(TRIP_CDS_FILE, cds, sizeof(cds));
    if (!have_kombi && !have_cds)
        return;
    char a[40], b[40], c[40];
    char pg[12][40];   /* paged box: the values, in the order they appear on the pages */
    const int paged = g_panel.paged;
    int v, w;
    double x;
    memset(g_panel.draw, PANEL_BG, sizeof(g_panel.draw));
    const int L = g_panel.w - PANEL_PAD_X, M = g_panel.w / 2, R = PANEL_PAD_X;
    /* title line: "Trip computer" and a rule from after it to the right padding, a little dimmer than the text */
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
                {   /* the cluster's overlay menu shows it (nbt_knob) */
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
    const int top[4] = {PANEL_PAD_Y + PANEL_LINE, PANEL_PAD_Y + 2 * PANEL_LINE, PANEL_PAD_Y + 3 * PANEL_LINE,
                        PANEL_PAD_Y + 4 * PANEL_LINE};
    /* 1: trip start, duration, distance (cluster) */
    if (strstr(kombi, "start=") && sscanf(strstr(kombi, "start=") + 6, "%d:%d", &v, &w) == 2 && v >= 0)
        snprintf(a, sizeof(a), I_CLOCK "%d:%02d", v, w);
    else
        strcpy(a, I_CLOCK "--:--");
    int hours = 0, minutes;
    kombi_value(kombi, "hours", &hours);
    if (kombi_value(kombi, "minutes", &minutes) && hours > 0)
        snprintf(b, sizeof(b), I_STOPWATCH "%d:%02d h", hours, minutes);
    else if (kombi_value(kombi, "minutes", &minutes))
        snprintf(b, sizeof(b), I_STOPWATCH "%d min", minutes);
    else
        strcpy(b, I_STOPWATCH "-- min");
    if (kombi_value(kombi, "km", &v))
        snprintf(c, sizeof(c), I_ROAD "%d km", v);
    else
        strcpy(c, I_ROAD "-- km");
    if (paged) {
        strcpy(pg[0], a);
        strcpy(pg[1], b);
        strcpy(pg[2], c);
    } else {
        panel_text_at(a, R, top[0], 0);
        panel_text_at(b, M, top[0], 1);
        panel_text_at(c, L, top[0], 2);
    }
    /* 2: average consumption and speed (cluster, x0.1; CDS averageConsumption2 / averageSpeed2 otherwise) */
    if (kombi_value(kombi, "cons", &v) && v < 4095)
        snprintf(a, sizeof(a), I_PUMP "%d.%d L/100km", v / 10, v % 10);
    else if (cds_value(cds, "driving.averageConsumption", "averageConsumption2", &x))
        snprintf(a, sizeof(a), I_PUMP "%.1f L/100km", x);
    else
        strcpy(a, I_PUMP "-- L/100km");
    if (kombi_value(kombi, "speed", &v) && v < 4095)
        snprintf(b, sizeof(b), I_GAUGE "%d.%d km/h", v / 10, v % 10);
    else if (cds_value(cds, "driving.averageSpeed", "averageSpeed2", &x))
        snprintf(b, sizeof(b), I_GAUGE "%.1f km/h", x);
    else
        strcpy(b, I_GAUGE "-- km/h");
    if (paged) {
        strcpy(pg[3], a);
        strcpy(pg[4], b);
    } else {
        panel_text_at(a, R, top[1], 0);
        panel_text_at(b, L, top[1], 2);
    }
    /* 3: range, tank, instantaneous consumption; CDS engine.consumption is a counter, not a rate (see README.md,
     * Info overlay) */
    if (cds_value(cds, "sensors.fuel", "range", &x))
        snprintf(a, sizeof(a), I_RANGE "%.0f km", x);
    else
        strcpy(a, I_RANGE "-- km");
    if (cds_value(cds, "sensors.fuel", "tanklevel", &x))
        snprintf(b, sizeof(b), I_CAN "%.0f L", x);
    else
        strcpy(b, I_CAN "-- L");
    {
        enum { SAMPLES = 6 };
        static long long when[SAMPLES];
        static long count[SAMPLES];
        static int n;
        static long scale = -1;
        if (scale < 0)
            scale = read_number(RT_DIR "/decoder.fuelscale", 1000);
        strcpy(c, I_DROP "-- L/h");
        if (cds_value(cds, "engine.consumption", "consumption", &x)) {
            if (n == SAMPLES) {
                memmove(when, when + 1, sizeof(when[0]) * (SAMPLES - 1));
                memmove(count, count + 1, sizeof(count[0]) * (SAMPLES - 1));
                --n;
            }
            when[n] = now_ms();
            count[n] = (long)x;
            ++n;
            long counts = 0;
            for (int i = 1; i < n; ++i)
                counts += (count[i] - count[i - 1]) & 0xffff;
            const double secs = n > 1 ? (when[n - 1] - when[0]) / 1000.0 : 0;
            if (secs >= 2.0) {
                const double lph = counts / secs * 0.0036 * scale / 1000.0;
                double speed = 0;
                if (cds_value(cds, "driving.speedActual", "speedActual", &speed) && speed >= 5)
                    snprintf(c, sizeof(c), lph / speed >= 0.9995 ? I_DROP "%.0f L/100km" : I_DROP "%.1f L/100km",
                             lph / speed * 100.0);   /* 100 and more (pulling away) without the decimal: fits */
                else
                    snprintf(c, sizeof(c), I_DROP "%.1f L/h", lph);
            }
        }
    }
    if (paged) {
        strcpy(pg[5], a);
        strcpy(pg[6], b);
        strcpy(pg[7], c);
    } else {
        /* "833 km  52 L  8.8 L/100km" does not fit at 380 px: the instantaneous consumption reads "L/100" then */
        if (R + panel_width(a) + 16 + panel_width(b) + 12 > L - panel_width(c)) {
            char* km = strstr(c, "L/100km");
            if (km)
                km[5] = 0;
        }
        panel_text_at(a, R, top[2], 0);
        panel_text_at(b, R + panel_width(a) + 16, top[2], 0);   /* tank right after range */
        panel_text_at(c, L, top[2], 2);
    }
    /* 4: outside, coolant and oil temperature, starter battery charge (CDS sensors.battery, percent, 255 = not
     * known), spread evenly over the line */
    char d[40];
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
    int total = 0;
    for (int i = 0; i < 4; ++i)
        total += panel_width(items[i]);
    if (L - R - total < 3 * 6 && have_out_value) {   /* hot engine and cold outside at 380 px: "-12°C" */
        snprintf(a, sizeof(a), I_THERMO "%.0f\xb0" "C", out_value);
        total = 0;
        for (int i = 0; i < 4; ++i)
            total += panel_width(items[i]);
    }
    {
        const int gap = (L - R - total) / 3;
        int xpos = R;
        for (int i = 0; i < 4; ++i) {
            panel_text_at(items[i], i == 3 ? L : xpos, top[3], i == 3 ? 2 : 0);
            xpos += panel_width(items[i]) + (gap > 4 ? gap : 4);
        }
    }
    g_panel.have = 1;
}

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

/* a palette entry as OnSubPicturePalette reads it: Y, Cr, Cb (BT.601 video range), each colour channel truncated and
 * stored as a byte without clamping (outside 0-255 it wraps): the nearest entry that stays inside */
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
        g_sub.x = (int)read_number(RT_DIR "/decoder.panelx", x);
        g_sub.y = (int)read_number(RT_DIR "/decoder.panely", y);
    }
    corner_mask();
}

/* after a stream is set up: the subpicture as large as its buffers, the palette, the box's settings */
void panel_open(void)
{
    if (g_sub.stream == g_car.stream)
        return;
    g_sub.stream = g_car.stream;
    g_panel.ok = 0;
    g_panel.shown = 0;
    g_sub_live = g_sub_failed = 0;
    g_sub.box_in = g_sub.vol_in = g_sub.fps_in = g_sub.live = g_sub.upload = 0;
    g_fps.on = 0;
    g_fps.at = 0;
    g_fps.value = -1;
    g_fps.w = g_fps.h = 0;
    g_vol.seq = -1;
    if (g_opt.width < PANEL_X + PANEL_W) {
        decoder_say("panel: window only %d wide (split screen), no box", g_opt.width);
        return;
    }
    if (!panel_possible(g_car.buf_w, g_car.out_h)) {   /* the box would be scaled with the picture */
        decoder_say("panel: stream buffers %dx%d, window %dx%d: no box", g_car.buf_w, g_car.out_h, g_opt.width,
                    g_opt.height);
        return;
    }
    if (!g_sub_mixer)
        return;
    panel_geometry();
    g_sub.flip = (int)read_number(RT_DIR "/decoder.panelflip", 0);
    {
        FILE* f = fopen(RT_DIR "/decoder.panelbg", "r");
        unsigned v;
        if (f) {
            if (fscanf(f, "%x", &v) == 1) {
                g_bg_r = v >> 24 & 255;
                g_bg_g = v >> 16 & 255;
                g_bg_b = v >> 8 & 255;
                g_bg_a = v & 255;
            }
            fclose(f);
        }
    }
    free(g_sub.frame);
    g_sub.fw = g_car.buf_w;
    g_sub.fh = g_car.out_h;
    g_sub.frame = (uint8_t*)calloc((size_t)g_sub.fw * g_sub.fh, 1);
    if (!g_sub.frame) {
        decoder_say("panel: out of memory");
        return;
    }
    /* palette: see g_vol_rgb */
    const unsigned luma = (299 * g_bg_r + 587 * g_bg_g + 114 * g_bg_b) / 1000;
    const double fg = luma > 128 ? 0 : 255, n = SUB_BOX_STEPS - 1;
    uint8_t palette[48];
    sub_ycrcb(0, 0, 0, palette);
    for (int k = 0; k < SUB_BOX_STEPS; ++k)
        sub_ycrcb(g_bg_r + (fg - g_bg_r) * k / n, g_bg_g + (fg - g_bg_g) * k / n, g_bg_b + (fg - g_bg_b) * k / n,
                  palette + 3 * (SUB_BOX_FIRST + k));
    for (int k = 0; k < 6; ++k)
        sub_ycrcb(g_vol_rgb[k][0], g_vol_rgb[k][1], g_vol_rgb[k][2], palette + 3 * (VOL_DARK + k));
    void* nv = g_car.nv;
    const uint32_t conf[2] = {(uint32_t)g_sub.fw, (uint32_t)g_sub.fh};
    const int r1 = ((nv_sub_configure_fn)nv_method(nv, NV_SUB_CONFIGURE))(nv, g_car.stream, conf);
    const int r2 = ((nv_sub_palette_fn)nv_method(nv, NV_SUB_PALETTE))(nv, g_car.stream, palette);
    void* const surface = *(void* const*)((const uint8_t*)g_car.stream + SUB_SURFACE_AT);
    const char* const kind = !g_panel.paged      ? ""
                             : g_panel.pages == 2 ? " (small)"
                             : g_panel.page == 2  ? " (car only)"
                                                  : " (trip only)";
    decoder_say("panel: subpicture %dx%d (configure 0x%08x, palette 0x%08x, surface %p), box %dx%d%s at %d,%d, "
        "background %02x%02x%02x%02x", g_sub.fw, g_sub.fh, r1, r2, surface, g_panel.w, g_panel.h, kind, g_sub.x,
        g_sub.y, g_bg_r, g_bg_g, g_bg_b, g_bg_a);
    if (r1 < 0 || r2 < 0 || !surface)
        return;
    g_panel.ok = 1;
    g_panel.text_at = 0;
    g_vol.off = access(RT_DIR "/decoder.novolume", F_OK) == 0;
    if (!g_vol.off)
        vol_base(0, 1);   /* ready before the first step */
}

/* the box into the frame if its picture changed */
static void box_put(void)
{
    sub_box();
    const size_t n = (size_t)g_panel.w * g_panel.h;
    if (g_sub.box_in && !memcmp(g_sub.box, g_sub.last, n))
        return;
    memcpy(g_sub.last, g_sub.box, n);
    sub_put(g_sub.x, g_sub.y, g_panel.w, g_panel.h, g_sub.box);
    if (!g_sub.box_in)
        decoder_say("panel: box shown");
    g_sub.box_in = 1;
    g_panel.shown = 1;
}

static void box_take(void)
{
    if (!g_sub.box_in)
        return;
    sub_put(g_sub.x, g_sub.y, g_panel.w, g_panel.h, 0);
    g_sub.box_in = 0;
    g_panel.shown = 0;
    decoder_say("panel: box hidden");
}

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
        }
    }
}

/* the frame rate overlay (decoder.showfps): a small box in the top corner with the pictures shown in the last
 * second, updated every second (see README.md, Frame rate overlay) */
static uint8_t g_fps_px[FPS_W * FPS_H];

/* coverage (of 16, 4 x 4 samples) of a w x h rectangle with corners of radius r, inset px inside it */
static int round_cover(int col, int row, int w, int h, double r0, double inset)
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

static void fps_draw(int value, int w, int h)
{
    char text[32];
    if (w > 0 && h > 0)
        snprintf(text, sizeof(text), "%dx%d  %d fps", w, h, value);
    else
        snprintf(text, sizeof(text), "%d fps", value);
    static uint8_t cov[FPS_W * FPS_H];
    memset(cov, 0, sizeof(cov));
    int x = 0;
    for (const char* t = text; *t; ++t)
        x += panel_glyphs[panel_glyph((unsigned char)*t)].advance;
    x = (FPS_W - x) / 2;
    const int top = (FPS_H - PANEL_FONT_HEIGHT) / 2;
    for (const char* t = text; *t; ++t) {
        const int g = panel_glyph((unsigned char)*t);
        const unsigned char* bits = panel_bits + panel_glyphs[g].offset;
        const int gw = panel_glyphs[g].width, gx = x + panel_glyphs[g].left;
        for (int row = 0; row < PANEL_FONT_HEIGHT; ++row)
            for (int col = 0; col < gw; ++col) {
                const int px = gx + col, py = top + row;
                if (px >= 0 && px < FPS_W && py >= 0 && py < FPS_H && bits[row * gw + col] > cov[py * FPS_W + px])
                    cov[py * FPS_W + px] = bits[row * gw + col];
            }
        x += panel_glyphs[g].advance;
    }
    for (int row = 0; row < FPS_H; ++row)
        for (int col = 0; col < FPS_W; ++col) {
            const int cover = round_cover(col, row, FPS_W, FPS_H, FPS_RADIUS, 0);
            const int inner = round_cover(col, row, FPS_W, FPS_H, FPS_RADIUS, 1);
            int index = cover > inner ? VOL_LIGHT : 0, alpha = 15;   /* opaque black (palette 0), the light outline */
            const unsigned tc = cov[row * FPS_W + col];
            if (tc >= 40) {
                index = tc < 110 ? VOL_LIGHT : tc < 190 ? VOL_EDGE : VOL_PALE;
                alpha = 15;
            }
            alpha = alpha * cover / 16;
            g_fps_px[row * FPS_W + col] = alpha ? (uint8_t)(alpha << 4 | index) : 0;
        }
}

/* the frame rate box's place: the top corner, past the navigation bar on its side (g_lay); not moved by "Alternative
 * overlay position" */
static int fps_x(void)
{
    return g_lay.right ? FPS_X : g_lay.bar + FPS_X;
}

static int fps_y(void)
{
    return FPS_Y;
}

/* once a second: the resolution and frame rate into the overlay while it is on and the window is shown */
static void fps_policy(long long now)
{
    pthread_mutex_lock(&g_box.lock);
    const unsigned long shown = g_fps_shown;
    const int w = g_fps_w, h = g_fps_h;
    pthread_mutex_unlock(&g_box.lock);
    const long long dt = g_fps.at ? now - g_fps.at : 0;
    const int value = dt > 0 ? (int)((shown - g_fps.last) * 1000 / dt) : -1;
    g_fps.last = shown;
    g_fps.at = now;
    const int want = g_fps.on && g_win.shown == 1 && value >= 0;
    if (!want) {
        if (g_sub.fps_in) {
            sub_put(fps_x(), fps_y(), FPS_W, FPS_H, 0);
            g_sub.fps_in = 0;
            g_fps.value = -1;
            g_fps.w = g_fps.h = 0;
        }
        return;
    }
    if (g_sub.fps_in && value == g_fps.value && w == g_fps.w && h == g_fps.h)
        return;
    fps_draw(value, w, h);
    sub_put(fps_x(), fps_y(), FPS_W, FPS_H, g_fps_px);
    g_sub.fps_in = 1;
    g_fps.value = value;
    g_fps.w = w;
    g_fps.h = h;
}

/* the first word of a small file: "left" / "right" give 0 / 1; -1 neither or no file */
static int side_of(const char* path)
{
    char b[16] = "";
    const int fd = open(path, O_RDONLY);
    if (fd >= 0) {
        const ssize_t n = read(fd, b, sizeof(b) - 1);
        b[n > 0 ? n : 0] = 0;
        close(fd);
    }
    return !strncmp(b, "right", 5) ? 1 : !strncmp(b, "left", 4) ? 0 : -1;
}

/* once a second (settings_poll): the overlays' layout (g_lay) from the driving side, the phone (CarPlay / Android Auto)
 * and "Alternative overlay position"; on a change, what is in the picture moves at once */
static void layout_poll(void)
{
    static int carplay = 1;   /* the last phone known: until one is, CarPlay's width (the wider) */
    char text[200] = "";
    const int fd = open(STATE_FILE, O_RDONLY);
    if (fd >= 0) {
        const ssize_t n = read(fd, text, sizeof(text) - 1);
        text[n > 0 ? n : 0] = 0;
        close(fd);
    }
    if (strstr(text, "kind=carplay"))
        carplay = 1;
    else if (strstr(text, "kind=android"))
        carplay = 0;
    const int side = side_of(RAM3_DRIVE_SIDE);
    const int right = side == 1;
    const long wanted = carplay ? read_number(RT_DIR "/decoder.cpbar", CP_NAVBAR_W)
                                : read_number(RT_DIR "/decoder.aabar", AA_NAVBAR_W);
    const int bar = wanted < 0 ? 0 : wanted > g_sub.fw / 2 ? g_sub.fw / 2 : (int)wanted;
    const int left = access(RT_DIR "/decoder.altoverlay", F_OK) == 0;
    if (right == g_lay.right && bar == g_lay.bar && left == g_lay.left)
        return;
    /* out of the picture at the old places, back in at the new ones */
    const int vol_in = g_sub.vol_in && !g_vol.fade, fps_in = g_sub.fps_in;
    if (g_sub.vol_in) {
        sub_put(vol_x(), vol_y(), VOL_W, VOL_H, 0);
        g_sub.vol_in = 0;
        g_vol.fade = 0;
    }
    if (fps_in)
        sub_put(fps_x(), fps_y(), FPS_W, FPS_H, 0);
    box_take();
    g_lay.right = right;
    g_lay.bar = bar;
    g_lay.left = left;
    panel_geometry();
    g_sub.dirty = 1;   /* the box back at its new place (panel_policy) */
    if (vol_in) {
        sub_put(vol_x(), vol_y(), VOL_W, VOL_H, g_vol_px);
        g_sub.vol_in = 1;
    }
    if (fps_in)
        sub_put(fps_x(), fps_y(), FPS_W, FPS_H, g_fps_px);
    decoder_say("overlays: %s's navigation bar on the %s, %d px; trip box on the %s%s (box at %d,%d, volume at %d,%d, "
        "frame rate at %d,%d)", carplay ? "CarPlay" : "Android Auto", right ? "right" : "left", g_lay.bar,
        left ? "left" : "right", left != right ? ", next to the bar" : "", g_sub.x, g_sub.y, vol_x(), vol_y(), fps_x(),
        fps_y());
}

/* once a second: the settings iDrive's menu changes while we run (aa_entry_plugin): the box's size, the volume popup,
 * the frame rate overlay, the overlays' places; a few access() / small reads, nothing else */
static void settings_poll(long long now)
{
    layout_poll();
    char size[16] = "";
    panel_read(RT_DIR "/decoder.panelsize", size, sizeof(size));
    if (strcmp(size, g_panel_size) != 0) {
        box_take();
        panel_geometry();
        g_panel.text_at = 0;
        decoder_say("panel: size now %s", g_panel.paged ? "small" : "full");
    }
    const int vol_off = access(RT_DIR "/decoder.novolume", F_OK) == 0;
    if (vol_off != g_vol.off) {
        g_vol.off = vol_off;
        decoder_say("volume popup %s", vol_off ? "off" : "on");
        if (vol_off && g_sub.vol_in) {
            sub_put(vol_x(), vol_y(), VOL_W, VOL_H, 0);
            g_sub.vol_in = 0;
            g_vol.fade = 0;
        }
        if (!vol_off) {
            g_vol.seq = -1;   /* the next line is only the starting point again */
            vol_base(0, 1);
        }
    }
    const int fps_on = access(RT_DIR "/decoder.showfps", F_OK) == 0;
    if (fps_on != g_fps.on) {
        g_fps.on = fps_on;
        decoder_say("frame rate overlay %s", fps_on ? "on" : "off");
    }
    if (g_fps.on || g_sub.fps_in)
        fps_policy(now);
    else
        g_fps.at = 0;
}

/* every window policy round (main thread): the box is drawn every second and put into the picture only while the
 * window is shown; the volume popup is vol_policy; one upload for both (see README.md, Info overlay) */
void panel_policy(void)
{
    if (!g_panel.ok)
        return;
    if (g_sub_failed) {   /* the picture first: nothing more in it for the rest of this program */
        decoder_say("panel: VideoRenderFrame failed with the subpicture in the picture, box and volume off");
        g_sub.box_in = g_sub.vol_in = g_sub.fps_in = 0;
        g_sub.upload = 1;
        sub_commit();
        g_panel.ok = 0;
        return;
    }
    const long long now = now_ms();
    const int want = access(PANEL_OFF_FILE, F_OK) != 0;
    if (g_panel.pages == 2) {   /* another page (page 2 file): drawn and uploaded at once */
        const int page = access(PANEL_PAGE2_FILE, F_OK) == 0 ? 2 : 1;
        if (page != g_panel.page) {
            g_panel.page = page;
            g_panel.text_at = 0;
            decoder_say("panel: page %d", page);
        }
    }
    if (now >= g_panel.text_at) {
        g_panel.text_at = now + 1000;
        settings_poll(now);
        panel_compose();
        g_sub.dirty = 1;
    }
    if (!want)
        box_take();
    else if (g_win.shown == 1 && g_panel.have && g_sub.dirty) {
        g_sub.dirty = 0;
        box_put();
    }
    vol_policy(now);
    sub_commit();
}

static void stats_maybe(void)
{
    const long long now = now_ms();
    if (!g_stat.since)
        g_stat.since = now;
    if (now - g_stat.since < 5000)
        return;
    pthread_mutex_lock(&g_box.lock);
    const double secs = (now - g_stat.since) / 1000.0;
    const unsigned long presents = g_stat.shown + g_stat.repeated + g_stat.present_errors;
    if (g_stat.received || g_stat.errors)
        decoder_say("stats %.1f s: received %lu (%.1f/s), decoded %lu (%.1f/s), shown %lu (%.1f/s) + %lu repeats, "
            "%lu replaced, %lu while hidden, %lu decode / %lu show errors; decode %.1f ms per call (max %.1f), "
            "show %.1f ms (max %.1f)",
            secs, g_stat.received, g_stat.received / secs, g_stat.decoded, g_stat.decoded / secs, g_stat.shown,
            g_stat.shown / secs, g_stat.repeated, g_stat.replaced, g_stat.hidden, g_stat.errors, g_stat.present_errors,
            g_stat.received ? g_stat.decode_us / 1000.0 / g_stat.received : 0.0, g_stat.decode_max / 1000.0,
            presents ? g_stat.upload_us / 1000.0 / presents : 0.0, g_stat.upload_max / 1000.0);
    if (g_hw.active)
        decoder_say("hw: %lu pictures decoded by the car, %lu errors so far", g_hw.pictures, g_hw.errors);
    const unsigned long total = g_stat.total;
    memset(&g_stat, 0, sizeof(g_stat));
    g_stat.total = total;
    g_stat.since = now;
    pthread_mutex_unlock(&g_box.lock);
}

/* one writer, until it closes the FIFO (0) or the program is told to stop (-1) */
static int read_session(int fd)
{
    size_t fill = 0, scan = 0;
    long start = -1;   /* the NAL unit being read */
    feed_reset();
    while (!g_quit) {
        if (!g_opt.bench) {
            window_policy();
            fd_set in;
            FD_ZERO(&in);
            FD_SET(fd, &in);
            /* 20 ms: reverse has to be seen quickly (camera_coming) */
            struct timeval wait = {0, 20000};
            if (select(fd + 1, &in, 0, 0, &wait) <= 0)
                continue;
        }
        stats_maybe();
        if (fill == INPUT_SIZE) {
            decoder_say("input: no start code in %d bytes, starting over", INPUT_SIZE);
            fill = scan = 0;
            start = -1;
        }
        const ssize_t n = read(fd, g_input + fill, INPUT_SIZE - fill);
        if (n == 0) {
            feed_end(fill, start);
            return 0;
        }
        if (n < 0) {
            if (errno == EINTR)
                continue;
            decoder_say("input: %s", strerror(errno));
            return 0;
        }
        fill += (size_t)n;
        start = feed_scan(fill, scan, start);
        if (start > 0) {
            memmove(g_input, g_input + start, fill - (size_t)start);
            fill -= (size_t)start;
            start = 0;
        }
        scan = fill > 3 ? fill - 3 : 1;
    }
    return -1;
}

static int run(void)
{
    if (!g_opt.bench && car_open() != 0)
        return 2;

    for (;;) {
        if (g_opt.ready)
            truncate_or_create_marker(g_opt.ready);
        decoder_say("input: waiting for a writer on %s", g_opt.input);
        int fd;
        do
            fd = open(g_opt.input, O_RDONLY);
        while (fd < 0 && errno == EINTR && !g_quit);
        if (fd < 0) {
            if (!g_quit)
                decoder_say("input: %s: %s", g_opt.input, strerror(errno));
            break;
        }
        /* the info box at the start of a session: shown only with "Show info overlay" in iDrive's Settings
         * (panel-at-start in the package); ticking it also shows or hides it at once */
        if (!g_opt.bench)
            panel_files_at_start();
        const long long t0 = now_ms();
        const int end = read_session(fd);
        close(fd);
        if (g_opt.bench) {
            const double secs = (now_ms() - t0) / 1000.0;
            decoder_say("bench: %lu pictures in %.2f s, %.1f pictures/s, %lu errors", g_stat.total, secs,
                secs > 0 ? g_stat.total / secs : 0.0, g_stat.errors);
            return 0;
        }
        if (end < 0)
            break;
        decoder_say("input: writer closed, %lu pictures so far; window hidden until the next session", g_stat.total);
        if (g_car.ready)
            window_set(0);
        g_win.shown = 0;
        g_win.last_picture = 0;
        g_win.stale_said = 0;
        decoder_reset();
    }
    decoder_say("stopping: window hidden, stream closed");
    car_close();
    usleep(200000);
    return 0;
}

static int kd_main(int argc, const char* const* argv)
{
    (void)argc;
    (void)argv;
    _exit(run());
}

/* g_box.posted on CLOCK_MONOTONIC, as nbt_carplay's cond_init_mono() (plugins/carplay/util/util.h), which runs on
 * the same head unit; -1 when there is no condition variable at all */
static int posted_cond_init(void)
{
    pthread_condattr_t a;
    int made = 0;
    if (pthread_condattr_init(&a) == 0) {
        if (pthread_condattr_setclock(&a, CLOCK_MONOTONIC) == 0)
            made = pthread_cond_init(&g_box.posted, &a) == 0;
        pthread_condattr_destroy(&a);
    }
    if (!made) {   /* the calendar clock, for the wait and for its end alike */
        g_wait_clock = CLOCK_REALTIME;
        decoder_say(
            "nbt_decoder: no condition variable on CLOCK_MONOTONIC: the repeat timer counts on the calendar clock");
        if (pthread_cond_init(&g_box.posted, 0) != 0) {
            decoder_say("nbt_decoder: no condition variable");
            return -1;
        }
    }
    return 0;
}

int main(int argc, char** argv)
{
    const int bad = parse_options(argc, argv);
    if (bad)
        return bad;
    if (!g_opt.input)
        return options_usage();
    if (posted_cond_init() != 0)
        return 2;
    g_opt.stale_ms = read_number("decoder.stale", 5000);
    g_opt.repeat_ms = read_number(RT_DIR "/decoder.repeat", 50);
    signal(SIGTERM, on_signal);
    signal(SIGINT, on_signal);
    signal(SIGPIPE, SIG_IGN);
    char timeout[16];
    snprintf(timeout, sizeof(timeout), "%ld", read_number(RT_DIR "/decoder.timeout", 3000));
    setenv("NV_NMSDK_TASK_TIMEOUT_MS", timeout, 0);
    decoder_say("nbt_decoder: %s %s, window %dx%d, %d fps, stale %ld ms, repeat after %ld ms%s%s",
        g_opt.bench ? "bench" : "input", g_opt.input, g_opt.width, g_opt.height, g_opt.fps, g_opt.stale_ms,
        g_opt.repeat_ms, g_opt.rows ? ", top rows only" : "", g_opt.hw ? ", hardware decoding (test)" : "");
    if (g_opt.bench)
        _exit(run());
    /* the video calls need libKD's thread setup: run inside NvKdLaunch */
    void* kd = dlopen("libKD.so", RTLD_NOW | RTLD_GLOBAL);
    int (*launch)(int (*)(int, const char* const*), int, char**) =
        kd ? (int (*)(int (*)(int, const char* const*), int, char**))dlsym(kd, "NvKdLaunch") : 0;
    if (!launch) {
        decoder_say("libKD.so: NvKdLaunch not found");
        _exit(2);
    }
    launch(kd_main, argc, argv);
    _exit(0);
}
