/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Valentin Radu. GNU GPL version 3 with the additional permission in NOTICE.md (GPLv3 parts). */

/* part of nbt_decoder.c's single translation unit: composing the info box's picture */

#define TRIP_KOMBI_FILE RAM3_TRIPKOMBI
#define TRIP_CDS_FILE RAM3_TRIP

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
                const long long now = decoder_now_ms();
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
            scale = decoder_read_number(RT_DIR "/decoder.fuelscale", 1000);
        strcpy(c, I_DROP "-- L/h");
        if (cds_value(cds, "engine.consumption", "consumption", &x)) {
            if (n == SAMPLES) {
                memmove(when, when + 1, sizeof(when[0]) * (SAMPLES - 1));
                memmove(count, count + 1, sizeof(count[0]) * (SAMPLES - 1));
                --n;
            }
            when[n] = decoder_now_ms();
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
