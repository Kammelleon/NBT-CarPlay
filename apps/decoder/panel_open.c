/* the subpicture set up for a new stream */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include "apps/decoder/base.h"
#include "apps/decoder/options.h"
#include "apps/decoder/car.h"
#include "apps/decoder/panel.h"
#include "apps/decoder/overlay.h"

/* background colour and opacity: decoder.panelbg, hex RRGGBBAA (default 000000B4), read when a stream is set up;
 * text colour and outline follow from it (see README.md, Info overlay) */
unsigned g_bg_r = 0, g_bg_g = 0, g_bg_b = 0, g_bg_a = 0xB4;

static const unsigned char g_vol_rgb[6][3] = {
    {26, 29, 31},     /* VOL_DARK: the panel */
    {83, 86, 87},     /* VOL_LIGHT: the panel's 1 px outline, as the box's: a quarter of the way to white */
    {180, 190, 192},  /* VOL_EDGE: the bar's outline */
    {4, 8, 12},       /* VOL_TRACK: the bar's empty part */
    {250, 246, 196},  /* VOL_CREAM: the bar's fill */
    {252, 253, 246},  /* VOL_PALE: the fill's edges and bright end, the speaker */
};

void panel_reset_for_reconfigure(void)
{
    if (g_sub.live) {
        const int r = ((nv_sub_abort_fn)nv_method(g_car.nv, NV_SUB_ABORT))(g_car.nv, g_car.stream);
        say("panel: aborting subpicture for reconfigure (0x%08x)", r);
    }
    g_sub.stream = 0;
    g_sub.live = 0;
    g_sub_live = 0;
    g_panel.ok = 0;
    g_panel.shown = 0;
}

/* a new stream: nothing of ours in its picture yet, the volume's next line only the starting point */
static void panel_forget_overlays(void)
{
    g_panel.ok = 0;
    g_panel.shown = 0;
    g_sub_live = g_sub_failed = 0;
    g_sub.box_in = g_sub.vol_in = g_sub.fps_in = g_sub.live = g_sub.upload = 0;
    g_fps.on = 0;
    g_fps.at = 0;
    g_fps.value = -1;
    g_fps.w = g_fps.h = 0;
    g_vol.seq = -1;
}

/* decoder.panelbg, hex RRGGBBAA */
static void panel_read_background(void)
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

/* the subpicture's 16 entries; see g_vol_rgb */
static void panel_palette(uint8_t* palette)
{
    const unsigned luma = (299 * g_bg_r + 587 * g_bg_g + 114 * g_bg_b) / 1000;
    const double fg = luma > 128 ? 0 : 255, n = SUB_BOX_STEPS - 1;
    sub_ycrcb(0, 0, 0, palette);
    for (int k = 0; k < SUB_BOX_STEPS; ++k)
        sub_ycrcb(g_bg_r + (fg - g_bg_r) * k / n, g_bg_g + (fg - g_bg_g) * k / n, g_bg_b + (fg - g_bg_b) * k / n,
                  palette + 3 * (SUB_BOX_FIRST + k));
    for (int k = 0; k < 6; ++k)
        sub_ycrcb(g_vol_rgb[k][0], g_vol_rgb[k][1], g_vol_rgb[k][2], palette + 3 * (VOL_DARK + k));
}

/* after a stream is set up: the subpicture as large as its buffers, the palette, the box's settings */
void panel_open(void)
{
    if (g_sub.stream == g_car.stream)
        return;
    g_sub.stream = g_car.stream;
    panel_forget_overlays();
    if (g_opt.width < PANEL_X + PANEL_W) {
        say("panel: window only %d wide (split screen), no box", g_opt.width);
        return;
    }
    if (!panel_possible(g_car.buf_w, g_car.out_h)) {   /* the box would be scaled with the picture */
        say("panel: stream buffers %dx%d, window %dx%d: no box", g_car.buf_w, g_car.out_h, g_opt.width, g_opt.height);
        return;
    }
    if (!g_sub_mixer)
        return;
    panel_geometry();
    g_sub.flip = (int)read_number(RT_DIR "/decoder.panelflip", 0);
    panel_read_background();
    free(g_sub.frame);
    g_sub.fw = g_car.buf_w;
    g_sub.fh = g_car.out_h;
    g_sub.frame = (uint8_t*)calloc((size_t)g_sub.fw * g_sub.fh, 1);
    if (!g_sub.frame) {
        say("panel: out of memory");
        return;
    }
    uint8_t palette[48];
    panel_palette(palette);
    void* nv = g_car.nv;
    const uint32_t conf[2] = {(uint32_t)g_sub.fw, (uint32_t)g_sub.fh};
    const int r1 = ((nv_sub_configure_fn)nv_method(nv, NV_SUB_CONFIGURE))(nv, g_car.stream, conf);
    const int r2 = ((nv_sub_palette_fn)nv_method(nv, NV_SUB_PALETTE))(nv, g_car.stream, palette);
    void* const surface = *(void* const*)((const uint8_t*)g_car.stream + SUB_SURFACE_AT);
    const char* const kind = !g_panel.paged      ? ""
                             : g_panel.pages == 2 ? " (small)"
                             : g_panel.page == 2  ? " (car only)"
                                                  : " (trip only)";
    say("panel: subpicture %dx%d (configure 0x%08x, palette 0x%08x, surface %p), box %dx%d%s at %d,%d, background "
        "%02x%02x%02x%02x", g_sub.fw, g_sub.fh, r1, r2, surface, g_panel.w, g_panel.h, kind, g_sub.x, g_sub.y, g_bg_r,
        g_bg_g, g_bg_b, g_bg_a);
    if (r1 < 0 || r2 < 0 || !surface)
        return;
    g_panel.ok = 1;
    g_panel.text_at = 0;
    g_vol.off = access(RT_DIR "/decoder.novolume", F_OK) == 0;
    if (!g_vol.off)
        vol_base(0, 1);   /* ready before the first step */
}
