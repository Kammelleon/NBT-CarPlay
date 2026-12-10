/* SPDX-License-Identifier: GPL-3.0-only
 * nbt_carplay: the AirPlay receiver, the display of the /info answer. */

/* Copyright (C) 2026 Valentin Radu */
#include "plugins/carplay/airplay/session.h"

static void safe_area(struct bp* area, int vh)
{
    struct bp* safe = bp_set(area, "safeArea", bp_dict());
    bp_set(safe, "widthPixels", bp_int(g_opt.width));
    bp_set(safe, "heightPixels", bp_int(vh));
    bp_set(safe, "originXPixels", bp_int(0));
    bp_set(safe, "originYPixels", bp_int(0));
    /* drawUIOutsideSafeArea=0 when the view area is shorter than the stream canvas (1280x480 inside 1280x720)
     * so all four corners round cleanly to black without wallpaper bleeding behind the dock */
    bp_set(safe, "drawUIOutsideSafeArea", bp_bool(vh == g_opt.height ? 1 : 0));
}

static void view_area(struct bp* disp)
{
    struct bp* list = bp_set(disp, "viewAreas", bp_array());
    struct bp* area = bp_add(list, bp_dict());
    const int vh = g_opt.view_height > 0 && g_opt.view_height <= g_opt.height ? g_opt.view_height : g_opt.height;
    bp_set(area, "viewAreaIndex", bp_int(0));
    bp_set(area, "widthPixels", bp_int(g_opt.width));
    bp_set(area, "heightPixels", bp_int(vh));
    bp_set(area, "originXPixels", bp_int(0));
    bp_set(area, "originYPixels", bp_int(0));
    bp_set(area, "viewAreaTransitionControl", bp_int(0));
    bp_set(area, "viewAreaStatusBarEdge", bp_int(0));
    bp_set(area, "viewAreaSupportsFocusTransfer", bp_bool(0));
    if (g_opt.rounded)   /* rounded corners: safe area over the visible view area */
        safe_area(area, vh);
}

void info_display(struct bp* d)
{
    struct bp* list = bp_set(d, "displays", bp_array());
    struct bp* disp = bp_add(list, bp_dict());
    bp_set(disp, "uuid", bp_str(MAIN_UUID));
    bp_set(disp, "type", bp_int(110));
    bp_set(disp, "maxFPS", bp_int(g_opt.fps));
    bp_set(disp, "widthPixels", bp_int(g_opt.width));
    bp_set(disp, "heightPixels", bp_int(g_opt.height));
    bp_set(disp, "widthPixelsMax", bp_int(g_opt.width));
    bp_set(disp, "heightPixelsMax", bp_int(g_opt.height));
    bp_set(disp, "widthPhysical", bp_int(g_opt.width_mm));
    bp_set(disp, "heightPhysical", bp_int(g_opt.height_mm));
    /* features: knobs (0x02), no touch; primary input: the knob (3; 1 = touch screen, 2 = touch pad: a guess from
     * Apple's AirPlay constants, xcertplay only uses 1) */
    bp_set(disp, "features", bp_int(0x02));
    bp_set(disp, "primaryInputDevice", bp_int(3));
    /* the initial UI and map appearance: automatic (0), so the iPhone follows setNightMode (see airplay_night_poll);
     * the keys ChairPlay sends, written here again */
    bp_set(disp, "uiAppearanceMode", bp_int(0));
    bp_set(disp, "uiAppearanceSetting", bp_int(0));
    bp_set(disp, "mapAppearanceMode", bp_int(0));
    bp_set(disp, "mapAppearanceSetting", bp_int(0));
    view_area(disp);
    bp_set(disp, "initialViewArea", bp_int(0));
    bp_set(disp, "adjacentViewAreas", bp_array());
    if (!g_opt.rounded)   /* square corners: the screen masks its own (see above) */
        bp_set(disp, "cornerMasks", bp_bool(1));
    say("airplay: /info corners: %s", g_opt.rounded ? "rounded (Prefer rounded corners)" : "square (cornerMasks)");
}
