/* SPDX-License-Identifier: GPL-3.0-only
 * nbt_carplay: the AirPlay receiver, the night mode the iPhone is told. */

/* Copyright (C) 2026 Valentin Radu */
#include <stdlib.h>
#include <string.h>
#include "plugins/carplay/airplay/session.h"
#include "core/contract/ram3_car.h"

#define COLOR_SCHEME_FILE "/var/opt/hmi/data/rw/NbtAndroidAutoRT/color-scheme"
#define HEADLIGHTS_FILE RAM3_HEADLIGHTS
static int g_night_told = -1;   /* what the iPhone was told on this event connection; -1 nothing yet */

/* 1 night, 0 day, -1 unknown (Automatic without the headlights' value: the iPhone keeps its own) */
static int night_wanted(const char** why)
{
    char b[96];
    int n = file_read(COLOR_SCHEME_FILE, b, sizeof(b) - 1);
    const char* p;
    if (n > 0) {
        b[n] = 0;
        if (!strncmp(b, "night", 5)) { *why = "Color scheme: Night"; return 1; }
        if (!strncmp(b, "day", 3)) { *why = "Color scheme: Day"; return 0; }
    }
    n = file_read(HEADLIGHTS_FILE, b, sizeof(b) - 1);
    if (n <= 0)
        return -1;
    b[n] = 0;
    p = strstr(b, "\"headlights\":");
    if (!p || p[13] < '0' || p[13] > '9')
        return -1;
    *why = "Automatic, the headlights";
    return atoi(p + 13) != 0;
}

void airplay_night_poll(void)
{
    static long long next;
    const char* why = "";
    struct bp* p;
    int n;
    if (ms_now() < next)
        return;
    next = ms_now() + 1000;
    if (!airplay_connected()) {
        g_night_told = -1;   /* a new event connection is told again */
        return;
    }
    n = night_wanted(&why);
    if (n < 0 || n == g_night_told)
        return;
    p = bp_dict();
    bp_set(p, "nightMode", bp_bool(n));
    send_simple("setNightMode", p);
    g_night_told = n;
    say("airplay: night mode %s (%s)", n ? "on" : "off", why);
}
