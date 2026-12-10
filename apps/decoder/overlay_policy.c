/* the volume popup and the info box over time */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include "core/contract/ram3_car.h"
#include "apps/decoder/base.h"
#include "apps/decoder/car.h"
#include "apps/decoder/window.h"
#include "apps/decoder/panel.h"
#include "apps/decoder/overlay.h"

struct volume_state g_vol = {-1, 0, 0, 0, 0, 0, 0, 0, 0, 0};

/* the volume popup: iDrive's own is behind the phone's picture, so ours is drawn into it, 540 x 84, centred (see
 * README.md, Volume popup) */
#define VOL_FILE RAM3_VOLUME

/* the popup for level / max into g_vol_px: the base, then the fill (cream, its top and bottom rows and its end
 * paler; the end fades in, dithered) */
static void vol_draw(int level, int max, int muted, int type)
{
    static const unsigned char bayer[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};
    if (muted != g_vol_base_muted || type != g_vol_base_type)
        vol_base(muted, type);
    memcpy(g_vol_px, g_vol_base, sizeof(g_vol_px));
    const int inner = VOL_BAR_W - 4;   /* outline and a 1 px gap on each side */
    const int fill = max > 0 ? (int)((double)inner * (level < 0 ? 0 : level > max ? max : level) / max + 0.5) : 0;
    for (int bry = 2; bry < VOL_BAR_H - 2; ++bry) {
        const int row = VOL_BAR_Y + bry;
        for (int bx = 2; bx < 2 + fill; ++bx) {
            const int col = VOL_BAR_X + bx, end = 2 + fill - bx;   /* 1 = the last column */
            const int glow = end <= VOL_GLOW && bayer[row & 3][col & 3] * VOL_GLOW >= (end - 1) * 16;
            const int index = bry == 2 || bry == VOL_BAR_H - 3 || end <= 2 || glow ? VOL_PALE : VOL_CREAM;
            g_vol_px[row * VOL_W + col] = (uint8_t)(15 << 4 | index);
        }
    }
}

/* the popup out of the picture */
void vol_take(void)
{
    sub_put(vol_x(), vol_y(), VOL_W, VOL_H, 0);
    g_sub.vol_in = 0;
    g_vol.fade = 0;
}

/* VOL_SHOW_MS after the last line: faded out, then out of the picture */
static void vol_fade(long long now)
{
    if (g_sub.vol_in && now >= g_vol.until + VOL_FADE_MS) {
        vol_take();
    } else if (g_sub.vol_in && now >= g_vol.until) {   /* fading: each step its alpha scaled down */
        const int step = 1 + (int)((now - g_vol.until) * VOL_FADE_STEPS / VOL_FADE_MS);   /* 1 .. VOL_FADE_STEPS */
        if (step != g_vol.fade && step < VOL_FADE_STEPS) {
            g_vol.fade = step;
            const int keep = VOL_FADE_STEPS - step;
            for (int i = 0; i < VOL_W * VOL_H; ++i) {
                const int a = (g_vol_px[i] >> 4) * keep / VOL_FADE_STEPS;
                g_vol_faded[i] = a ? (uint8_t)(a << 4 | (g_vol_px[i] & 15)) : 0;
            }
            sub_put(vol_x(), vol_y(), VOL_W, VOL_H, g_vol_faded);
        }
    }
}

/* every window policy round: a new line in VOL_FILE shows the popup, VOL_SHOW_MS after the last one it goes */
static void vol_policy(long long now)
{
    if (g_vol.off)
        return;
    if (now >= g_vol.read_at) {
        g_vol.read_at = now + VOL_POLL_MS;
        char line[64] = "";
        long seq;
        int level, max, muted = 0, type = 1;
        FILE* f = fopen(VOL_FILE, "r");
        if (f) {
            if (!fgets(line, sizeof(line), f))
                line[0] = 0;
            fclose(f);
        } else if (g_vol.seq == -1) {
            /* no volume file yet at startup: the first volume change (seq 1) shows the popup */
            g_vol.seq = 0;
        }
        if (sscanf(line, "%ld %d %d %d %d", &seq, &level, &max, &muted, &type) >= 3 && seq != g_vol.seq) {
            const int first = g_vol.seq == -1;
            g_vol.seq = seq;
            if (!first && g_win.shown == 1) {
                if (g_vol.shown++ < 20)
                    say("volume: %d of %d%s", level, max, muted ? ", muted" : "");
                if (!g_sub.vol_in || g_vol.fade || level != g_vol.level || max != g_vol.max ||
                    muted != g_vol.muted || type != g_vol.type) {
                    vol_draw(level, max, muted, type);
                    sub_put(vol_x(), vol_y(), VOL_W, VOL_H, g_vol_px);
                }
                g_vol.level = level;
                g_vol.max = max;
                g_vol.muted = muted;
                g_vol.type = type;
                g_vol.until = now + VOL_SHOW_MS;
                g_vol.fade = 0;
                g_sub.vol_in = 1;
            }
        }
    }
    vol_fade(now);
}

/* every window policy round (main thread): the box is drawn every second and put into the picture only while the
 * window is shown; the volume popup is vol_policy; one upload for both (see README.md, Info overlay) */
void panel_policy(void)
{
    if (!g_panel.ok)
        return;
    if (g_sub_failed) {   /* the picture first: nothing more in it for the rest of this program */
        say("panel: VideoRenderFrame failed with the subpicture in the picture, box and volume off");
        g_sub.box_in = g_sub.vol_in = g_sub.fps_in = 0;
        g_sub.upload = 1;
        sub_commit();
        g_panel.ok = 0;
        return;
    }
    const long long now = now_ms();
    const int want = access(PANEL_OFF_FILE, F_OK) != 0;
    if (g_panel.pages == 2) {   /* another page (page 2 file): drawn and uploaded at once */
        const int page = access(PANEL_PAGE2_FILE, F_OK) == 0 ? 2 : 1;
        if (page != g_panel.page) {
            g_panel.page = page;
            g_panel.text_at = 0;
            say("panel: page %d", page);
        }
    }
    if (now >= g_panel.text_at) {
        g_panel.text_at = now + 1000;
        settings_poll(now);
        panel_compose();
        g_sub.dirty = 1;
    }
    if (!want)
        box_take();
    else if (g_win.shown == 1 && g_panel.have && g_sub.dirty) {
        g_sub.dirty = 0;
        box_put();
    }
    vol_policy(now);
    sub_commit();
}
