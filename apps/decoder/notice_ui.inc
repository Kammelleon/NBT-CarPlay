/* SPDX-License-Identifier: GPL-3.0-only */

/* stability notice thread state and window and subpicture lock */
/* Copyright (C) 2026 Valentin Radu */

/* acquire before g_box.lock */
static pthread_mutex_t g_ui = PTHREAD_MUTEX_INITIALIZER;
static pthread_t g_notice_thread;

static volatile int g_notice_started;
static int g_notice_ran;

static int g_notice_check;

int ui_lock(void)
{
    if (!g_notice_started)
        return 0;
    pthread_mutex_lock(&g_ui);
    return 1;
}

void ui_unlock(int locked)
{
    if (locked)
        pthread_mutex_unlock(&g_ui);
}

int notice_started(void)
{
    return g_notice_started;
}

int notice_check(void)
{
    return g_notice_check;
}

int notice_is_on(void)
{
    return g_notice.on;
}

int notice_join(void)
{
    const int notice = g_notice_ran;
    if (notice) {
        pthread_join(g_notice_thread, 0);
        g_notice_started = g_notice_ran = 0;
    }
    return notice;
}
