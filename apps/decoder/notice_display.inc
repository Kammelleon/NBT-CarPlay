/* SPDX-License-Identifier: GPL-3.0-only */

/* display mailbox waiting, stream priming and notice presents */
/* Copyright (C) 2026 Valentin Radu */

/* use the condition variable clock because the car can step its calendar clock */
static int display_wait_repeat(long wait_ms)
{
    struct timespec until;
    clock_gettime(g_wait_clock, &until);
    until.tv_nsec += wait_ms % 1000 * 1000000;
    until.tv_sec += wait_ms / 1000 + until.tv_nsec / 1000000000;
    until.tv_nsec %= 1000000000;
    return pthread_cond_timedwait(&g_box.posted, &g_box.lock, &until) == ETIMEDOUT && !g_box.fresh &&
           !g_box.pause_req;
}

static int display_wait_picture(int* have)
{
    int repeat = 0;
    for (;;) {
        if (g_quit) {
            pthread_cond_broadcast(&g_box.state);
            pthread_mutex_unlock(&g_box.lock);
            return -1;
        }
        if (g_box.clear_have) {
            *have = 0;
            if (g_notice_started)
                g_box.have = 0;
            g_box.clear_have = 0;
        }
        if (g_box.pause_req) {
            g_box.paused = 1;
            pthread_cond_broadcast(&g_box.state);
            pthread_cond_wait(&g_box.posted, &g_box.lock);
            continue;
        }
        g_box.paused = 0;
        if (g_box.fresh || repeat)
            break;
        const int phone = g_win.shown == 1;
        if (g_notice_started && *have && !phone && g_boot_prime > 0) {
            repeat = 1;
            break;
        }
        if (!*have || (phone ? g_opt.repeat_ms <= 0 : !g_notice_started || !g_notice_window)) {
            pthread_cond_wait(&g_box.posted, &g_box.lock);
            continue;
        }
        if (!phone && g_notice_kick) {
            repeat = 1;
            break;
        }
        const long wait_ms = phone ? g_opt.repeat_ms : NOTICE_REPEAT_MS;
        if (display_wait_repeat(wait_ms))
            repeat = 1;
    }
    return repeat;
}

struct notice_present_stats {
    long long notice_last, notice_since, notice_us, notice_max_us;
    unsigned notice_presents, notice_failed;
};

static void display_notice_count(int show, int kick, struct notice_present_stats* stats)
{
    const long long now = decoder_now_ms();
    if (kick || now - stats->notice_last >= NOTICE_REPEAT_MS - 5) {
        stats->notice_last = now;
        if (!stats->notice_since)
            stats->notice_since = now;
        const unsigned long errors = g_stat.present_errors;
        const long long t0 = decoder_now_us();
        car_present(&g_box.pic[show], 1);
        stats->notice_failed += g_stat.present_errors > errors;
        const long long dt = decoder_now_us() - t0;
        stats->notice_us += dt;
        stats->notice_max_us = dt > stats->notice_max_us ? dt : stats->notice_max_us;
        ++stats->notice_presents;
        if (now - stats->notice_since >= 5000) {
            decoder_say("notice: %u presents alone over iDrive in %.1f s (%.1f/s), %u failed, %.1f ms each (max %.1f)",
                stats->notice_presents, (now - stats->notice_since) / 1000.0,
                stats->notice_presents * 1000.0 / (now - stats->notice_since),
                stats->notice_failed, stats->notice_us / 1000.0 / stats->notice_presents,
                stats->notice_max_us / 1000.0);
            stats->notice_since = stats->notice_us = stats->notice_max_us = 0;
            stats->notice_presents = stats->notice_failed = 0;
        }
    }
}

static void display_present(int show, int repeat, int have, int kick, int notice, int prime,
                            struct notice_present_stats* stats)
{
    if (g_win.shown == 1) {
        car_present(&g_box.pic[show], repeat);
        if (g_notice_started)
            g_stream_primed = 1;
    } else if (!g_notice_started) {
        /* without the notice, a hidden window stays silent */
    } else if (prime > 0 && have) {
        car_present(&g_box.pic[show], 1);
        if (prime == 1) {
            usleep(150000);
            g_stream_primed = 1;
            decoder_say("notice: stream primed (%d frames)", BUFFERS);
        } else
            usleep(16000);
    } else if (notice && have) {
        display_notice_count(show, kick, stats);
    }
}

void* display_thread(void* arg)
{
    (void)arg;
    int have = 0;
    struct notice_present_stats stats = {0};
    for (;;) {
        pthread_mutex_lock(&g_box.lock);
        const int repeat = display_wait_picture(&have);
        if (repeat < 0)
            return 0;
        if (!repeat) {
            const int take = g_box.newest;
            g_box.newest = g_box.showing;
            g_box.showing = take;
            g_box.fresh = 0;
            have = 1;
            if (g_notice_started)
                g_box.have = 1;
            if (g_win.shown != 1)
                ++g_stat.hidden;
        }
        int kick = 0, notice = 0, prime = 0;
        if (g_notice_started) {
            kick = g_notice_kick;
            notice = g_notice_window;
            prime = g_win.shown != 1 ? (g_boot_prime > 0 ? g_boot_prime-- : 0) : (g_boot_prime = 0, 0);
            g_notice_kick = 0;
        }
        const int show = g_box.showing;
        pthread_mutex_unlock(&g_box.lock);
        display_present(show, repeat, have, kick, notice, prime, &stats);
    }
}
