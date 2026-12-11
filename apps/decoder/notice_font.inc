/* SPDX-License-Identifier: GPL-3.0-only */

/* stability notice font loading and buffers */
/* Copyright (C) 2026 Valentin Radu */

static void notice_free(void)
{
    free(g_notice.bits);
    free(g_notice.ink);
    free(g_notice.px);
    free(g_notice.cover);
    free(g_notice.inner);
    g_notice.bits = g_notice.ink = g_notice.px = g_notice.cover = g_notice.inner = 0;
    g_notice.font_h = g_notice.box_h = g_notice.panel_w = 0;
}

static int notice_font_buffers(const char* path, uint8_t* data, size_t head, unsigned bytes, int height)
{
    const int box_h = 2 * NOTICE_PAD_Y + 3 * height + 2 * NOTICE_GAP;
    const size_t box = (size_t)NOTICE_W_MAX * box_h;
    g_notice.bits = (uint8_t*)malloc(bytes ? bytes : 1);
    g_notice.ink = (uint8_t*)malloc(box);
    g_notice.px = (uint8_t*)malloc(box);
    g_notice.cover = (uint8_t*)malloc(box);
    g_notice.inner = (uint8_t*)malloc(box);
    if (!g_notice.bits || !g_notice.ink || !g_notice.px || !g_notice.cover || !g_notice.inner) {
        say("notice: out of memory, no notice");
        free(data);
        notice_free();
        return -1;
    }
    memcpy(g_notice.bits, data + head, bytes);
    free(data);
    g_notice.font_h = height;
    g_notice.box_h = box_h;
    g_notice.panel_w = 0;
    say("notice: font %s, %d px high, %u bytes", path, height, bytes);
    return 0;
}

static int notice_font_load(const char* path)
{
    if (g_notice.font_h)
        return 0;
    const int fd = open(path, O_RDONLY);
    if (fd < 0) {
        say("notice: no font (%s), no notice", path);
        return -1;
    }
    uint8_t* data = (uint8_t*)malloc(NOTICE_FONT_MAX);
    size_t n = 0;
    ssize_t r;
    while (data && n < NOTICE_FONT_MAX && (r = read(fd, data + n, NOTICE_FONT_MAX - n)) > 0)
        n += (size_t)r;
    close(fd);
    const size_t head = 8 + 8 * NOTICE_GLYPHS + 4;
    const unsigned bytes = n >= head ? (unsigned)data[head - 4] | (unsigned)data[head - 3] << 8 |
                                           (unsigned)data[head - 2] << 16 | (unsigned)data[head - 1] << 24
                                     : 0;
    if (!data || n < head || memcmp(data, "NBTF", 4) != 0 || data[4] != 1 || data[7] != NOTICE_GLYPHS || !data[5] ||
        bytes != n - head) {
        say("notice: font %s not usable (%u bytes), no notice", path, (unsigned)n);
        free(data);
        return -1;
    }
    const int height = data[5];
    for (int k = 0; k < NOTICE_GLYPHS; ++k) {
        const uint8_t* g = data + 8 + 8 * k;
        struct notice_glyph* const out = &g_notice.glyph[k];
        out->advance = (signed char)g[0];
        out->left = (signed char)g[1];
        out->width = g[2];
        out->offset = (unsigned)g[4] | (unsigned)g[5] << 8 | (unsigned)g[6] << 16 | (unsigned)g[7] << 24;
        if ((size_t)out->offset + (size_t)out->width * height > bytes) {
            say("notice: font %s: glyph %d outside its bytes, no notice", path, k + 32);
            free(data);
            return -1;
        }
    }
    return notice_font_buffers(path, data, head, bytes, height);
}
