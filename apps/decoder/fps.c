/* the frame rate overlay */
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "apps/decoder/display.h"
#include "apps/decoder/window.h"
#include "apps/decoder/panel.h"
#include "apps/decoder/overlay.h"

struct fps_state g_fps = {0, -1, 0, 0, 0, 0};

/* the frame rate overlay (decoder.showfps): a small box in the top corner with the pictures shown in the last
 * second, updated every second (see README.md, Frame rate overlay) */
uint8_t g_fps_px[FPS_W * FPS_H];

static void fps_draw(int value, int w, int h)
{
    char text[32];
    if (w > 0 && h > 0)
        snprintf(text, sizeof(text), "%dx%d  %d fps", w, h, value);
    else
        snprintf(text, sizeof(text), "%d fps", value);
    static uint8_t cov[FPS_W * FPS_H];
    memset(cov, 0, sizeof(cov));
    fps_text_cover(text, cov);
    for (int row = 0; row < FPS_H; ++row)
        for (int col = 0; col < FPS_W; ++col) {
            const int cover = round_cover(col, row, FPS_W, FPS_H, FPS_RADIUS, 0);
            const int inner = round_cover(col, row, FPS_W, FPS_H, FPS_RADIUS, 1);
            int index = cover > inner ? VOL_LIGHT : 0, alpha = 15;   /* opaque black (palette 0), the light outline */
            const unsigned tc = cov[row * FPS_W + col];
            if (tc >= 40) {
                index = tc < 110 ? VOL_LIGHT : tc < 190 ? VOL_EDGE : VOL_PALE;
                alpha = 15;
            }
            alpha = alpha * cover / 16;
            g_fps_px[row * FPS_W + col] = alpha ? (uint8_t)(alpha << 4 | index) : 0;
        }
}

/* the frame rate box's place: the top corner, past the navigation bar on its side (g_lay); not moved by "Alternative
 * overlay position" */
int fps_x(void)
{
    return g_lay.right ? FPS_X : g_lay.bar + FPS_X;
}

int fps_y(void)
{
    return FPS_Y;
}

/* once a second: the resolution and frame rate into the overlay while it is on and the window is shown */
void fps_policy(long long now)
{
    pthread_mutex_lock(&g_box.lock);
    const unsigned long shown = g_fps_shown;
    const int w = g_fps_w, h = g_fps_h;
    pthread_mutex_unlock(&g_box.lock);
    const long long dt = g_fps.at ? now - g_fps.at : 0;
    const int value = dt > 0 ? (int)((shown - g_fps.last) * 1000 / dt) : -1;
    g_fps.last = shown;
    g_fps.at = now;
    const int want = g_fps.on && g_win.shown == 1 && value >= 0;
    if (!want) {
        if (g_sub.fps_in) {
            sub_put(fps_x(), fps_y(), FPS_W, FPS_H, 0);
            g_sub.fps_in = 0;
            g_fps.value = -1;
            g_fps.w = g_fps.h = 0;
        }
        return;
    }
    if (g_sub.fps_in && value == g_fps.value && w == g_fps.w && h == g_fps.h)
        return;
    fps_draw(value, w, h);
    sub_put(fps_x(), fps_y(), FPS_W, FPS_H, g_fps_px);
    g_sub.fps_in = 1;
    g_fps.value = value;
    g_fps.w = w;
    g_fps.h = h;
}
