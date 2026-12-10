/* SPDX-License-Identifier: GPL-3.0-only
 * nbt_carplay: the AirPlay receiver, the current session and its counters. */

/* Copyright (C) 2026 Valentin Radu */
#include "plugins/carplay/airplay/session.h"

pthread_mutex_t airplay_mutex = PTHREAD_MUTEX_INITIALIZER;   /* g_cur and event sends */
struct session* g_cur;
int g_sessions;
int g_open;
const struct iap2_carplay* g_wireless;              /* wireless: the iAP2 tunnel's CarPlay parameters */
int airplay_connected(void)
{
    int r;
    pthread_mutex_lock(&airplay_mutex);
    r = g_cur && g_cur->ev_s >= 0;
    pthread_mutex_unlock(&airplay_mutex);
    return r;
}

int airplay_sessions(void)
{
    int r;
    pthread_mutex_lock(&airplay_mutex);
    r = g_sessions;
    pthread_mutex_unlock(&airplay_mutex);
    return r;
}

int airplay_open(void)
{
    int r;
    pthread_mutex_lock(&airplay_mutex);
    r = g_open;
    pthread_mutex_unlock(&airplay_mutex);
    return r;
}

int airplay_active(void)
{
    int r;
    pthread_mutex_lock(&airplay_mutex);
    r = g_cur != 0;
    pthread_mutex_unlock(&airplay_mutex);
    return r;
}

void airplay_wireless(const struct iap2_carplay* cp)
{
    g_wireless = cp;
}
