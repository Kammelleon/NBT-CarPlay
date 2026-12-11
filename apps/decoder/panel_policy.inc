/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Valentin Radu. GNU GPL version 3 with the additional permission in NOTICE.md (GPLv3 parts). */

/* part of nbt_decoder.c's single translation unit: the overlays' round and the statistics */

/* every window policy round (main thread): the box is drawn every second and put into the picture only while the
 * window is shown; the volume popup is vol_policy; one upload for both (see README.md, Info overlay) */
void panel_policy(void)
{
    if (!g_panel.ok)
        return;
    if (g_sub_failed) {   /* the picture first: nothing more in it for the rest of this program */
        decoder_say("panel: VideoRenderFrame failed with the subpicture in the picture, box, volume and notice off");
        g_sub.box_in = g_sub.vol_in = g_sub.fps_in = g_sub.notice_in = 0;
        g_sub.upload = 1;
        sub_commit();
        g_panel.ok = 0;
        return;
    }
    const long long now = decoder_now_ms();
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
    if (!want) {
        if (g_sub.box_in) {
            box_take();
            if (g_notice_started)
                notice_on_top();
        }
    } else if (g_win.shown == 1 && g_panel.have && g_sub.dirty) {
        g_sub.dirty = 0;
        box_put();
        if (g_notice_started)
            notice_on_top();
    }
    vol_policy(now);
    sub_commit();
}

static void stats_maybe(void)
{
    const long long now = decoder_now_ms();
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
