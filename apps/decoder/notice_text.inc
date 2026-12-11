/* SPDX-License-Identifier: GPL-3.0-only */

/* stability notice countdown and glyph drawing */
/* Copyright (C) 2026 Valentin Radu */

static void notice_read(long long now)
{
    if (now < g_notice.read_at)
        return;
    g_notice.read_at = now + 250;
    char text[64];
    int state = NOTICE_NONE;
    long end = 0;
    const int fd = open(NOTICE_FILE, O_RDONLY);
    if (fd >= 0) {
        const ssize_t n = read(fd, text, sizeof(text) - 1);
        close(fd);
        text[n > 0 ? n : 0] = 0;
        if (sscanf(text, "checking %ld", &end) == 1)
            state = NOTICE_CHECKING;
        else if (sscanf(text, "validated %ld", &end) == 1)
            state = NOTICE_VALIDATED;
    }
    const long s = (long)(now / 1000);
    if ((state == NOTICE_CHECKING && s > end + 15) || (state == NOTICE_VALIDATED && s >= end))
        state = NOTICE_NONE;
    if (state != g_notice.state)
        say("notice: %s (%ld s left)",
            state == NOTICE_CHECKING ? "checking" : state == NOTICE_VALIDATED ? "validated" : "none",
            state == NOTICE_NONE ? 0L : end - s);
    g_notice.state = state;
    g_notice.end = end;
}

static int notice_secs(long long now)
{
    const long long left = (long long)g_notice.end * 1000 - now;
    return left <= 0 ? 0 : (int)((left + 999) / 1000);
}

static int notice_width(const char* t)
{
    int w = 0;
    for (; *t; ++t)
        if (*t >= 32 && *t <= 126)
            w += g_notice.glyph[*t - 32].advance;
    return w;
}

static void notice_text_at(const char* t, int cx, int top, int w)
{
    int x = cx - notice_width(t) / 2;
    for (; *t; ++t) {
        if (*t < 32 || *t > 126)
            continue;
        const struct notice_glyph* const g = &g_notice.glyph[*t - 32];
        const unsigned char* bits = g_notice.bits + g->offset;
        const int gx = x + g->left;
        for (int row = 0; row < g_notice.font_h; ++row) {
            const int y = top + row;
            if (y < 0 || y >= g_notice.box_h)
                continue;
            for (int col = 0; col < g->width; ++col) {
                const int px = gx + col;
                const unsigned a = bits[row * g->width + col];
                if (px >= 0 && px < w && a > g_notice.ink[y * w + px])
                    g_notice.ink[y * w + px] = (uint8_t)a;
            }
        }
        x += g->advance;
    }
}
