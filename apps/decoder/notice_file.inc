/* SPDX-License-Identifier: GPL-3.0-only */

/* stability notice export in the emulator overlay format */
/* Copyright (C) 2026 Valentin Radu */

static int notice_file_pixels(uint8_t* rgba, int look)
{
    uint8_t rgb[16][3];
    memset(rgb, 0, sizeof(rgb));
    memcpy(rgb[NOTICE_TEXT], g_notice_rgb[g_notice.state == NOTICE_CHECKING ? 1 : 2], 3);
    memcpy(rgb[NOTICE_BG], g_notice_panel_rgb[0], 3);
    memcpy(rgb[NOTICE_EDGE], g_notice_panel_rgb[1], 3);
    memcpy(rgb[NOTICE_CORNER], g_notice_panel_rgb[2], 3);
    const int n = g_notice.w * g_notice.h;
    for (int i = 0; i < n; ++i) {
        const uint8_t b = g_notice.px[i];
        const unsigned a = (b >> 4) * 17u;
        for (int k = 0; k < 3; ++k)
            rgba[4 * i + k] = (uint8_t)(look ? rgb[b & 15][k] * a / 255 : rgb[b & 15][k]);
        rgba[4 * i + 3] = (uint8_t)(look ? 255 : a);
    }
    return n;
}

static int notice_to_file(const char* path, int look, int fw, int fh, volatile int* quit)
{
    uint8_t* const rgba = (uint8_t*)malloc((size_t)NOTICE_W_MAX * g_notice.box_h * 4);
    if (!rgba)
        return 1;
    char tmp[256];
    snprintf(tmp, sizeof(tmp), "%s.tmp", path);
    say("notice: into %s for the emulator's overlay, as %s", path,
        look ? "alone over iDrive" : "over the phone's picture");
    uint32_t seq = 0;
    int written = 0, last_state = -1, last_secs = -1;
    while (!*quit) {
        const long long now = now_ms();
        notice_read(now);
        if (g_notice.state == NOTICE_NONE) {
            if (written) {
                unlink(path);
                say("notice: none, %s removed", path);
            }
            written = 0;
            last_state = -1;
        } else {
            const int secs = notice_secs(now);
            if (g_notice.state != last_state || secs != last_secs) {
                g_notice.secs = secs;
                notice_draw(look, fw, fh);
                const int n = notice_file_pixels(rgba, look);
                const uint32_t hdr[8] = {0x4f54424eu, ++seq, 1, (uint32_t)g_notice.x, (uint32_t)g_notice.y,
                                         (uint32_t)g_notice.w, (uint32_t)g_notice.h, 0};
                FILE* f = fopen(tmp, "wb");
                const int ok = f && fwrite(hdr, sizeof hdr, 1, f) == 1 && fwrite(rgba, 4, (size_t)n, f) == (size_t)n;
                if (f && fclose(f) == 0 && ok && rename(tmp, path) == 0) {
                    if (g_notice.state != last_state)
                        say("notice: %s, %dx%d at %d,%d",
                            g_notice.state == NOTICE_CHECKING ? "checking" : "validated",
                            g_notice.w, g_notice.h, g_notice.x, g_notice.y);
                    written = 1;
                    last_state = g_notice.state;
                    last_secs = secs;
                } else
                    unlink(tmp);
            }
        }
        usleep(100000);
    }
    free(rgba);
    return 0;
}
