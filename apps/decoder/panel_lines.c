/* the info box's first three lines */
#include <stdio.h>
#include <string.h>
#include "apps/decoder/base.h"
#include "apps/decoder/panel.h"

/* line 1: trip start, duration, distance (cluster) */
void panel_line_trip(const char* kombi, int paged, char pg[][40], const int top[4], int L, int M, int R)
{
    char a[40], b[40], c[40];
    int v, w;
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
}

/* line 2: average consumption and speed (cluster, x0.1; CDS averageConsumption2 / averageSpeed2 otherwise) */
void panel_line_averages(const char* kombi, const char* cds, int paged, char pg[][40], const int top[4], int L,
                                int R)
{
    char a[40], b[40];
    int v;
    double x;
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
}

/* line 3 into the paged box's values or into the drawing */
static void panel_line_fuel_put(const char* a, const char* b, char* c, int paged, char pg[][40], const int top[4],
                                int L, int R)
{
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
}

/* line 3: range, tank, instantaneous consumption; CDS engine.consumption is a counter, not a rate (see README.md,
 * Info overlay) */
void panel_line_fuel(const char* cds, int paged, char pg[][40], const int top[4], int L, int R)
{
    char a[40], b[40], c[40];
    double x;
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
    panel_line_fuel_put(a, b, c, paged, pg, top, L, R);
}
