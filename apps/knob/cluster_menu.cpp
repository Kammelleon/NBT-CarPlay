// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0

// nbt_knob: the instrument cluster's lists: the track list and the overlay menu

#include "apps/knob/knob.hpp"
#include "apps/knob/cluster.hpp"
#include "apps/knob/fifo.hpp"
#include "apps/knob/session.hpp"
#define printf stamped

namespace knob {
namespace kl {
// the track playing: nbt_carplay's file with CarPlay, the Android Auto session's media metadata otherwise (title,
// artist, queue position)
static const char* nowFile() { return carPlaySession() ? RAM3_CP_NOWPLAYING : RAM3_NOWPLAYING; }
static std::string nowTitle() {
    std::string s;
    readText(nowFile(), s);
    return split(s, '\n')[0];
}
// the title as the track list shows it: "|| " before it while paused (the cluster's font has no play / pause signs),
// nothing while playing; /fs/ram3/nbt-aa-media (2 playing, 3 paused) comes from either phone; a change redraws it
std::string shownTitle() { return (mediaState() == 3 ? "|| " : "") + nowTitle(); }
// a track list can be shown: a session runs and its title comes (CarPlay always; Android Auto once the phone has sent
// a title: before that, and with a phone that sends none, the roller keeps its keys)
bool trackList() {
    return sessionRunning() && (carPlaySession() || access(RAM3_NOWPLAYING, F_OK) == 0);
}
// the track list: the cluster draws symbol 01 (top) as next, 02 (bottom) as previous; closes after 10 s (a track
// change can take a while)
void mediaList(unsigned focus) {
    g_title = shownTitle();
    begin(kMedia, kombi::skipListInfo(), kMediaMs);
    add(kombi::symbolRow(1, 2), "next");
    add(kombi::textRow(g_title, true), "playpause");
    add(kombi::symbolRow(2, 1), "prev");
    g_cur.focus = focus;
}
void mediaKey(unsigned key, const char* what) {
    if (!key) return;
    wheelKeyLine(key, 1, what);
    wheelKeyLine(key, 0, what);
}

// the overlay's mode now: 0 Trip (small, page 1), 1 Vehicle (small, page 2), 2 Hidden, 3 Large (nbt_decoder's files)
int overlayMode() {
    if (access(RAM3_PANEL_OFF, F_OK) == 0) return 2;
    std::string s;
    if (readText(rt("decoder.panelsize").c_str(), s) && !s.compare(0, 4, "full")) return 3;
    return access(RAM3_PANEL_PAGE2, F_OK) == 0 ? 1 : 0;
}
// switches the overlay and keeps it for the next session: panel-at-start ("Show info overlay"), decoder.panelsize
// ("Use large info overlay"), decoder.panelpage2 (the small box starts on its second page, nbt_decoder)
void overlaySet(int mode) {
    static const char* const names[] = { "Trip", "Vehicle", "Hidden", "Large" };
    if (mode == 2) {
        touchFile(RAM3_PANEL_OFF, 0);
        unlink(rt("panel-at-start").c_str());
    } else {
        if (mode == 3) touchFile(rt("decoder.panelsize").c_str(), "full\n");
        else {
            unlink(rt("decoder.panelsize").c_str());
            if (mode == 1) {
                touchFile(RAM3_PANEL_PAGE2, 0);
                touchFile(rt("decoder.panelpage2").c_str(), 0);
            } else {
                unlink(RAM3_PANEL_PAGE2);
                unlink(rt("decoder.panelpage2").c_str());
            }
        }
        touchFile(rt("panel-at-start").c_str(), 0);
        unlink(RAM3_PANEL_OFF);
    }
    printf("[Cluster] overlay: %s (kept for the next session)\n", names[mode]);
}
void menuList(unsigned focus) {
    begin(kMenu, kombi::stationListInfo(), kTimeoutMs);
    std::string avg = "Start average";
    if (access(RAM3_AVGSPEED, F_OK) == 0) {
        std::string v;   // nbt_decoder: the average so far, once a second ("--" before the first second)
        readText(RAM3_AVGSPEED_NOW, v);
        v = split(v, '\n')[0];
        char b[16] = "--";
        if (!v.empty() && v[0] != '-') snprintf(b, sizeof(b), "%.0f", atof(v.c_str()));
        avg = std::string("Average ") + b + " km/h";
    }
    add(kombi::stationRow(avg), "avg");
    add(kombi::stationRow("Trip"), "mode 0");
    add(kombi::stationRow("Vehicle"), "mode 1");
    add(kombi::stationRow("Hidden"), "mode 2");
    add(kombi::stationRow("Large"), "mode 3");
    const bool alt = access(rt("decoder.altoverlay").c_str(), F_OK) == 0;
    add(kombi::stationRow(alt ? "Alt. position: on" : "Alt. position: off"), "alt");
    g_cur.active = 2 + overlayMode();
    g_cur.focus = focus ? focus : 1;
}
}  // namespace kl
}  // namespace knob
