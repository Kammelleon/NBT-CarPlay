/* SPDX-License-Identifier: GPL-3.0-only */

/* stability notice startup and polling thread */
/* Copyright (C) 2026 Valentin Radu */

static void* notice_thread(void* arg)
{
    (void)arg;
    while (!g_quit) {
        pthread_mutex_lock(&g_ui);
        notice_apply(decoder_now_ms());
        const int busy = g_notice.state != NOTICE_NONE || g_notice.on || g_sub.notice_in;
        pthread_mutex_unlock(&g_ui);
        if (!busy && access(NOTICE_FILE, F_OK) != 0) {
            pthread_mutex_lock(&g_ui);
            notice_free();
            if (g_notice_colour) {
                g_notice_colour = 0;
                if (g_car.ready && g_panel.ok) {
                    uint8_t palette[48];
                    sub_palette_make(palette);
                    const int r = ((nv_sub_palette_fn)nv_method(g_car.nv, NV_SUB_PALETTE))(g_car.nv, g_car.stream,
                                                                                           palette);
                    decoder_say("notice: palette entry 0 black again (SubPicturePalette 0x%08x)", r);
                }
            }
            g_notice_started = 0;
            pthread_mutex_unlock(&g_ui);
            decoder_say("notice: the check is over, its thread ends");
            break;
        }
        usleep(busy ? 20000 : 250000);
    }
    return 0;
}

static void notice_prepare(void)
{
    g_notice_check = !g_opt.bench && access(NOTICE_FILE, F_OK) == 0;
    if (g_notice_check) {
        notice_read(decoder_now_ms());
        if (g_notice.state == NOTICE_NONE) {
            decoder_say("notice: %s is left over, no notice", NOTICE_FILE);
            g_notice_check = 0;
        }
    }
    if (g_notice_check) {
        const char* const slot = getenv("NBT_AA_SLOT");
        char font[200];
        snprintf(font, sizeof(font), "%s/%s/%s", RT_DIR, slot && *slot && !strchr(slot, '/') ? slot : ".",
                 NOTICE_FONT_FILE);
        if (notice_font_load(font) != 0)
            g_notice_check = 0;
    }
}

static void notice_start(void)
{
    if (g_notice_check) {
        if (pthread_create(&g_notice_thread, 0, notice_thread, 0) == 0)
            g_notice_started = g_notice_ran = 1;
        else
            decoder_say("notice: thread did not start, no stability notice");
        boot_picture();
    }
}
