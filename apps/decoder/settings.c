/* the overlay settings iDrive's menu changes while we run */
#include <string.h>
#include <unistd.h>
#include "core/contract/ram3_car.h"
#include "apps/decoder/base.h"
#include "apps/decoder/window.h"
#include "apps/decoder/panel.h"
#include "apps/decoder/overlay.h"

/* the first word of a small file: "left" / "right" give 0 / 1; -1 neither or no file */
static int side_of(const char* path)
{
    char b[16] = "";
    read_small(path, b, sizeof(b));
    return !strncmp(b, "right", 5) ? 1 : !strncmp(b, "left", 4) ? 0 : -1;
}

/* once a second (settings_poll): the overlays' layout (g_lay) from the driving side, the phone (CarPlay / Android Auto)
 * and "Alternative overlay position"; on a change, what is in the picture moves at once */
static void layout_poll(void)
{
    static int carplay = 1;   /* the last phone known: until one is, CarPlay's width (the wider) */
    char text[200] = "";
    read_small(STATE_FILE, text, sizeof(text));
    if (strstr(text, "kind=carplay"))
        carplay = 1;
    else if (strstr(text, "kind=android"))
        carplay = 0;
    const int side = side_of(RAM3_DRIVE_SIDE);
    const int right = side == 1;
    const long wanted = carplay ? read_number(RT_DIR "/decoder.cpbar", CP_NAVBAR_W)
                                : read_number(RT_DIR "/decoder.aabar", AA_NAVBAR_W);
    const int bar = wanted < 0 ? 0 : wanted > g_sub.fw / 2 ? g_sub.fw / 2 : (int)wanted;
    const int left = access(RT_DIR "/decoder.altoverlay", F_OK) == 0;
    if (right == g_lay.right && bar == g_lay.bar && left == g_lay.left)
        return;
    /* out of the picture at the old places, back in at the new ones */
    const int vol_in = g_sub.vol_in && !g_vol.fade, fps_in = g_sub.fps_in;
    if (g_sub.vol_in) {
        vol_take();
    }
    if (fps_in)
        sub_put(fps_x(), fps_y(), FPS_W, FPS_H, 0);
    box_take();
    g_lay.right = right;
    g_lay.bar = bar;
    g_lay.left = left;
    panel_geometry();
    g_sub.dirty = 1;   /* the box back at its new place (panel_policy) */
    if (vol_in) {
        sub_put(vol_x(), vol_y(), VOL_W, VOL_H, g_vol_px);
        g_sub.vol_in = 1;
    }
    if (fps_in)
        sub_put(fps_x(), fps_y(), FPS_W, FPS_H, g_fps_px);
    say("overlays: %s's navigation bar on the %s, %d px; trip box on the %s%s (box at %d,%d, volume at %d,%d, frame "
        "rate at %d,%d)", carplay ? "CarPlay" : "Android Auto", right ? "right" : "left", g_lay.bar,
        left ? "left" : "right", left != right ? ", next to the bar" : "", g_sub.x, g_sub.y, vol_x(), vol_y(), fps_x(),
        fps_y());
}

/* once a second: the settings iDrive's menu changes while we run (aa_entry_plugin): the box's size, the volume popup,
 * the frame rate overlay, the overlays' places; a few access() / small reads, nothing else */
void settings_poll(long long now)
{
    layout_poll();
    char size[16] = "";
    panel_read(RT_DIR "/decoder.panelsize", size, sizeof(size));
    if (strcmp(size, g_panel_size) != 0) {
        box_take();
        panel_geometry();
        g_panel.text_at = 0;
        say("panel: size now %s", g_panel.paged ? "small" : "full");
    }
    const int vol_off = access(RT_DIR "/decoder.novolume", F_OK) == 0;
    if (vol_off != g_vol.off) {
        g_vol.off = vol_off;
        say("volume popup %s", vol_off ? "off" : "on");
        if (vol_off && g_sub.vol_in) {
            vol_take();
        }
        if (!vol_off) {
            g_vol.seq = -1;   /* the next line is only the starting point again */
            vol_base(0, 1);
        }
    }
    const int fps_on = access(RT_DIR "/decoder.showfps", F_OK) == 0;
    if (fps_on != g_fps.on) {
        g_fps.on = fps_on;
        say("frame rate overlay %s", fps_on ? "on" : "off");
    }
    if (g_fps.on || g_sub.fps_in)
        fps_policy(now);
    else
        g_fps.at = 0;
}

/* the page and the info box itself at the start of a session */
void panel_files_at_start(void)
{
    /* the paged box starts on its first page, on its second with decoder.panelpage2 (the cluster's overlay
     * menu keeps "Vehicle" so) */
    if (access(RT_DIR "/decoder.panelpage2", F_OK) == 0)
        touch_file(PANEL_PAGE2_FILE);
    else
        unlink(PANEL_PAGE2_FILE);
    if (access(RT_DIR "/panel-at-start", F_OK) == 0)
        unlink(PANEL_OFF_FILE);
    else
        touch_file(PANEL_OFF_FILE);
}
