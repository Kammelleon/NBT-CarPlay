// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0

// nbt_knob: the instrument cluster's lists: the roller's turns and push, the PHONE key

#include "apps/knob/knob.hpp"
#include "apps/knob/call.hpp"
#include "apps/knob/cluster.hpp"
#include "apps/knob/fifo.hpp"
#include "apps/knob/redirect.hpp"
#include "apps/knob/session.hpp"
#include "apps/knob/wheel.hpp"
#include "core/base/clock.h"
#define printf stamped

namespace knob {
namespace kl {
static bool callNow() { return g_call.st >= 1 && g_call.st <= 5; }
static bool moveFocus(int dir) {
    for (int i = (int)g_cur.focus - 1 + dir; i >= 0 && i < (int)g_cur.rows.size(); i += dir)
        if (!g_cur.act[i].empty()) { g_cur.focus = (unsigned)i + 1; return true; }
    return false;
}
static void act(nbt::most::Client& most, const std::string& a) {
    printf("[Cluster] push on \"%s\" (%s)\n", a.c_str(), kKindName[g_cur.kind]);
    if (a == "accept" || a == "hangup") mediaKey(79, a == "accept" ? "CLUSTER_ACCEPT" : "CLUSTER_HANG_UP");
    else if (a == "reject") command("end");
    else if (a == "redial") { command("redial"); close(most, "redial"); }
    else if (a == "phoneapp") { telPhoneApp("CLUSTER"); close(most, "Phone app"); }
    else if (!a.compare(0, 5, "dial ")) { command(a); close(most, "dialling"); }
    else if (a == "prev") mediaKey(88, "CLUSTER_PREVIOUS");
    else if (a == "next") mediaKey(87, "CLUSTER_NEXT");
    else if (a == "playpause") mediaKey(g_wheelPush, "CLUSTER_PLAY_PAUSE");
    else if (a == "avg") {
        const char* const file = RAM3_AVGSPEED;
        if (unlink(file) == 0) printf("[Cluster] average speed off\n");
        else {
            char b[32];
            snprintf(b, sizeof(b), "%lld\n", clock_ms());
            touchFile(file, b);
            printf("[Cluster] average speed on\n");
        }
        menuList(g_cur.focus);
        show(most, "average speed");
    } else if (!a.compare(0, 5, "mode ")) {
        overlaySet(atoi(a.c_str() + 5));
        g_cur.active = 0;   // a new mark: 0 first, then the row, as the HMI marks a new station
        position(most);
        g_cur.active = 2 + overlayMode();
        position(most);
    } else if (a == "alt") {
        const std::string f = rt("decoder.altoverlay");
        if (unlink(f.c_str()) != 0) touchFile(f.c_str(), 0);
        printf("[Cluster] alternative overlay position %s\n", access(f.c_str(), F_OK) == 0 ? "on" : "off");
        menuList(g_cur.focus);
        show(most, "alternative position");
    }
}
// in a call with its list closed (5 s after it opened): the list again, for the roller's push and its turns
static bool callAgain(nbt::most::Client& most, const char* why) {
    if (g_call.st != 4 && g_call.st != 5) return false;
    if (telModeOn() && carPlaySession()) { callList(); show(most, why); }
    return true;
}
// dir +1 a step down (0x7e), -1 up: in a list it moves the focus; with none open (or "Call ended") the track list opens
// with the focus on the arrow of that direction (up next, down previous) and skips nothing: a push on the arrow skips
void onTurn(nbt::most::Client& most, int dir) {
    if (g_cur.kind != kNone && g_cur.kind != kEnded) {
        if (moveFocus(dir)) position(most);
        extend();
        return;
    }
    if (callAgain(most, "turn")) return;   // in a call: its list again
    if (callNow()) return;   // no track skips during the iPhone's call
    if (!wheelAllowed(dir > 0 ? "WHEEL_DOWN" : "WHEEL_UP")) return;
    if (trackList()) {
        mediaList(dir > 0 ? 3 : 1);
        show(most, "turn");
        return;
    }
    mediaKey(dir > 0 ? g_wheelDown : g_wheelUp, dir > 0 ? "WHEEL_DOWN" : "WHEEL_UP");
}
void onPush(nbt::most::Client& most) {
    if (g_cur.kind != kNone && g_cur.focus && !g_cur.act[g_cur.focus - 1].empty()) {
        const std::string a = g_cur.act[g_cur.focus - 1];
        extend();
        act(most, a);
        return;
    }
    if (callAgain(most, "push") || callNow() || g_cur.kind == kRing || g_cur.kind == kDial) return;
    if (!wheelAllowed("WHEEL_PUSH")) return;
    if (trackList()) { mediaList(2); show(most, "push"); return; }
    mediaKey(g_wheelPush, "WHEEL_PUSH");
}
// the radio panel's skip keys (onPanelSkip): dir +1 next, -1 previous, at once, as on the car's own sources; not
// during the iPhone's call, and only on the phone's source (on the others the key is the car's)
void onSkip(int dir) {
    if (callNow() || !sessionRunning() || !wheelAllowed(dir > 0 ? "PANEL_NEXT" : "PANEL_PREVIOUS")) return;
    mediaKey(dir > 0 ? 87 : 88, dir > 0 ? "PANEL_NEXT" : "PANEL_PREVIOUS");
}
void onLong(nbt::most::Client& most) {
    if (g_cur.kind == kRecents || g_cur.kind == kFavs) {
        phoneList(g_cur.kind == kRecents); show(most, "long push"); return;
    }
    if (g_cur.kind == kRing || g_cur.kind == kDial) return;
    if (g_cur.kind == kMenu) { close(most, "long push"); return; }
    if (!sessionRunning()) return;
    menuList(1);
    show(most, "long push");
}
void onPhone(nbt::most::Client& most) {
    if ((g_cur.kind == kRecents || g_cur.kind == kFavs) && g_cur.focus && !g_cur.act[g_cur.focus - 1].empty()) {
        act(most, g_cur.act[g_cur.focus - 1]);
        return;
    }
    phoneList(access(kFavFirst, F_OK) == 0);
    show(most, "PHONE");
    g_cur.againAt = clock_ms() + kAgainMs;   // after the HMI's "Connect telephone" in any case
    if (!g_hmiHeard) g_cur.lateAt = clock_ms() + kLateMs;   // and after its close, unless its notifications come
}
}  // namespace kl
}  // namespace knob
