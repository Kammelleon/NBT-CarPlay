/* SPDX-License-Identifier: GPL-3.0-only */

/* phone window policy and transition to the stability notice */
/* Copyright (C) 2026 Valentin Radu */

static void window_policy_locked(void);
void window_policy(void)
{
    const int ui = ui_lock();
    window_policy_locked();
    ui_unlock(ui);
}

static void window_policy_locked(void)
{
    const long long now = decoder_now_ms();
    const int camera = camera_coming(now);

    int show = g_win.last_picture && access(HIDDEN_FILE, F_OK) != 0 && session_running(now) &&
               !debug_interaction(now) && camera != 2;
    if (show && g_opt.stale_ms && now - g_win.last_picture >= g_opt.stale_ms) {
        if (!g_win.stale_said)
            decoder_say("window: no picture for %ld ms, hidden", g_opt.stale_ms);
        g_win.stale_said = 1;
        show = 0;
    }
    if (show)
        g_win.hide_from = 0;
    else {
        if (!g_win.hide_from)
            g_win.hide_from = now + 400;
        if (g_win.shown == 1 && now < g_win.hide_from && !camera)
            show = 1;
    }
    if (!g_car.ready || (show == g_win.shown && now < g_win.refresh_at)) {
        panel_policy();
        return;
    }
    if (show != g_win.shown)
        decoder_say("window: %s%s", show ? "shown" : "hidden",
            show || !camera ? "" : camera == 2 ? " at once (reverse)" : " at once (parking assistant)");
    if (!notice_started())
        window_set(show);
    else {
        if (show && notice_is_on()) {
            g_win.shown = 1;
            notice_apply(now);
        } else if (!show) {
            g_win.shown = 0;
            notice_apply(now);
        }
        if (show || !notice_is_on())
            window_set(show);
    }
    g_win.shown = show;
    g_win.refresh_at = now + 2000;
    panel_policy();
}
