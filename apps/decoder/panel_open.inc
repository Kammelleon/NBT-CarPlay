/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Valentin Radu. GNU GPL version 3 with the additional permission in NOTICE.md (GPLv3 parts). */

/* part of nbt_decoder.c's single translation unit: opening the subpicture, putting the box in and out */

/* after a stream is set up: the subpicture as large as its buffers, the palette, the box's settings */
void panel_open(void)
{
    if (g_sub.stream == g_car.stream)
        return;
    g_sub.stream = g_car.stream;
    g_panel.ok = 0;
    g_panel.shown = 0;
    g_sub_live = g_sub_failed = 0;
    g_sub.box_in = g_sub.vol_in = g_sub.fps_in = g_sub.live = g_sub.upload = 0;
    g_fps.on = 0;
    g_fps.at = 0;
    g_fps.value = -1;
    g_fps.w = g_fps.h = 0;
    g_vol.seq = -1;
    if (g_opt.width < PANEL_X + PANEL_W) {
        decoder_say("panel: window only %d wide (split screen), no box", g_opt.width);
        return;
    }
    if (!panel_possible(g_car.buf_w, g_car.out_h)) {   /* the box would be scaled with the picture */
        decoder_say("panel: stream buffers %dx%d, window %dx%d: no box", g_car.buf_w, g_car.out_h, g_opt.width,
                    g_opt.height);
        return;
    }
    if (!g_sub_mixer)
        return;
    panel_geometry();
    g_sub.flip = (int)decoder_read_number(RT_DIR "/decoder.panelflip", 0);
    {
        FILE* f = fopen(RT_DIR "/decoder.panelbg", "r");
        unsigned v;
        if (f) {
            if (fscanf(f, "%x", &v) == 1) {
                g_bg_r = v >> 24 & 255;
                g_bg_g = v >> 16 & 255;
                g_bg_b = v >> 8 & 255;
                g_bg_a = v & 255;
            }
            fclose(f);
        }
    }
    free(g_sub.frame);
    g_sub.fw = g_car.buf_w;
    g_sub.fh = g_car.out_h;
    g_sub.frame = (uint8_t*)calloc((size_t)g_sub.fw * g_sub.fh, 1);
    if (!g_sub.frame) {
        decoder_say("panel: out of memory");
        return;
    }
    /* palette: see g_vol_rgb */
    const unsigned luma = (299 * g_bg_r + 587 * g_bg_g + 114 * g_bg_b) / 1000;
    const double fg = luma > 128 ? 0 : 255, n = SUB_BOX_STEPS - 1;
    uint8_t palette[48];
    sub_ycrcb(0, 0, 0, palette);
    for (int k = 0; k < SUB_BOX_STEPS; ++k)
        sub_ycrcb(g_bg_r + (fg - g_bg_r) * k / n, g_bg_g + (fg - g_bg_g) * k / n, g_bg_b + (fg - g_bg_b) * k / n,
                  palette + 3 * (SUB_BOX_FIRST + k));
    for (int k = 0; k < 6; ++k)
        sub_ycrcb(g_vol_rgb[k][0], g_vol_rgb[k][1], g_vol_rgb[k][2], palette + 3 * (VOL_DARK + k));
    void* nv = g_car.nv;
    const uint32_t conf[2] = {(uint32_t)g_sub.fw, (uint32_t)g_sub.fh};
    const int r1 = ((nv_sub_configure_fn)nv_method(nv, NV_SUB_CONFIGURE))(nv, g_car.stream, conf);
    const int r2 = ((nv_sub_palette_fn)nv_method(nv, NV_SUB_PALETTE))(nv, g_car.stream, palette);
    void* const surface = *(void* const*)((const uint8_t*)g_car.stream + SUB_SURFACE_AT);
    const char* const kind = !g_panel.paged      ? ""
                             : g_panel.pages == 2 ? " (small)"
                             : g_panel.page == 2  ? " (car only)"
                                                  : " (trip only)";
    decoder_say("panel: subpicture %dx%d (configure 0x%08x, palette 0x%08x, surface %p), box %dx%d%s at %d,%d, "
        "background %02x%02x%02x%02x", g_sub.fw, g_sub.fh, r1, r2, surface, g_panel.w, g_panel.h, kind, g_sub.x,
        g_sub.y, g_bg_r, g_bg_g, g_bg_b, g_bg_a);
    if (r1 < 0 || r2 < 0 || !surface)
        return;
    g_panel.ok = 1;
    g_panel.text_at = 0;
    g_vol.off = access(RT_DIR "/decoder.novolume", F_OK) == 0;
    if (!g_vol.off)
        vol_base(0, 1);   /* ready before the first step */
}

/* the box into the frame if its picture changed */
static void box_put(void)
{
    sub_box();
    const size_t n = (size_t)g_panel.w * g_panel.h;
    if (g_sub.box_in && !memcmp(g_sub.box, g_sub.last, n))
        return;
    memcpy(g_sub.last, g_sub.box, n);
    sub_put(g_sub.x, g_sub.y, g_panel.w, g_panel.h, g_sub.box);
    if (!g_sub.box_in)
        decoder_say("panel: box shown");
    g_sub.box_in = 1;
    g_panel.shown = 1;
}

static void box_take(void)
{
    if (!g_sub.box_in)
        return;
    sub_put(g_sub.x, g_sub.y, g_panel.w, g_panel.h, 0);
    g_sub.box_in = 0;
    g_panel.shown = 0;
    decoder_say("panel: box hidden");
}
