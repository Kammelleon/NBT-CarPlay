// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0

// nbt_knob: the instrument cluster's lists: sending and closing a list, the phone and call lists

#include "apps/knob/knob.hpp"
#include "apps/knob/cluster.hpp"
#include "apps/knob/fifo.hpp"
#include "core/base/clock.h"
#define printf stamped

namespace knob {
namespace kl {
// the whole list, under a new id, as the HMI: content (transmission type 1), position, info
void show(nbt::most::Client& most, const char* why) {
    List& c = g_cur;
    c.id = newId();
    send(most, kombi::kContent, kombi::content(c.id, c.rows), 1);
    send(most, kombi::kPosition, kombi::position(c.id, (unsigned)c.rows.size(), c.active, c.focus), 0);
    send(most, kombi::kInfo, kombi::info(c.id, c.info), 0);
    c.sentMs = clock_ms();
    std::string t;
    for (size_t i = 0; i < c.rows.size(); ++i) {
        if (i) t += " | ";
        t += c.rows[i].text.empty() ? (c.rows[i].sym == 1 ? "<prev>" : c.rows[i].sym == 2 ? "<next>" : "")
                : c.rows[i].text;
    }
    printf("[Cluster] %s (%s), list %02X: %s; focus %u%s\n", kKindName[c.kind], why, c.id, t.c_str(), c.focus,
           c.active ? ", marked" : "");
}
void position(nbt::most::Client& most) {
    send(most, kombi::kPosition, kombi::position(g_cur.id, (unsigned)g_cur.rows.size(), g_cur.active, g_cur.focus), 0);
}
void close(nbt::most::Client& most, const char* why) {
    if (g_cur.kind == kNone) return;
    const uint8_t id = newId();
    send(most, kombi::kContent, kombi::content(id, std::vector<kombi::Row>()), 1);
    send(most, kombi::kPosition, kombi::position(id, 0, 0, 0), 0);
    send(most, kombi::kInfo, kombi::info(id, kombi::closedInfo((uint16_t)g_signal)), 0);
    printf("[Cluster] %s closed (%s)\n", kKindName[g_cur.kind], why);
    g_cur.kind = kNone;
}

void begin(Kind k, const kombi::Info& info, int timeoutMs) {
    g_cur.kind = k;
    g_cur.rows.clear();
    g_cur.act.clear();
    g_cur.info = info;
    g_cur.focus = g_cur.active = 0;
    g_cur.until = timeoutMs ? clock_ms() + timeoutMs : 0;
    g_cur.againAt = g_cur.lateAt = 0;
}
void add(const kombi::Row& r, const std::string& act) { g_cur.rows.push_back(r); g_cur.act.push_back(act); }
static void addText(const std::string& t, const std::string& act) { add(kombi::textRow(t, !act.empty()), act); }
void extend() {
    if (g_cur.until)
        g_cur.until = clock_ms() + (g_cur.kind == kEnded ? kEndedMs : g_cur.kind == kMedia ? kMediaMs : kTimeoutMs);
}

// the phone's signal bars: the iPhone's signal strength (nbt_carplay, 0..5)
static kombi::Info phone(kombi::Info i) {
    std::string s;
    if (readText(RAM3_CP_SIGNAL, s) && !s.empty()) g_signal = atoi(s.c_str());
    i.phone = 1;
    i.signal = (uint16_t)(g_signal < 0 ? 0 : g_signal);
    return i;
}

void phoneList(bool favs) {
    const char* const path = favs ? RAM3_CP_FAVOURITES : RAM3_CP_RECENTS;
    std::string s;
    const bool have = readText(path, s);
    begin(favs ? kFavs : kRecents, phone(kombi::phoneListInfo()), kTimeoutMs);
    const std::vector<std::string> ls = split(s, '\n');
    for (size_t i = 0; i < ls.size() && g_cur.rows.size() < kMaxRows; ++i) {
        const std::vector<std::string> f = split(ls[i], '\t');   // type, number, name
        if (f.size() < 3 || (f[1].empty() && f[2].empty())) continue;
        // favourites: "★ name" (the cluster's font has U+2605, unlike most symbols)
        addText(std::string(favs ? "\xe2\x98\x85 " : "") + (f[2].empty() ? f[1] : f[2]),
                f[1].empty() ? std::string("-") : "dial " + f[1]);
    }
    if (g_cur.rows.empty()) {   // the iPhone sent no list: what works without one
        addText("Redial", "redial");
        addText("Phone app", "phoneapp");
        addText(favs ? (have ? "No favourites" : "Favourites not available")
                     : (have ? "No recent calls" : "Recent calls not available"), "");
    }
    g_cur.focus = 1;
}
static std::string callName() {
    if (!g_call.name.empty()) return g_call.name;
    return g_call.number.empty() ? "Unknown number" : g_call.number;
}
void ringList() {
    begin(kRing, phone(kombi::callInfo(2)), 0);
    addText(callName(), "");
    addText("Accept", "accept");
    addText("Reject", "reject");
    g_cur.focus = 2;
}
void dialList() {
    begin(kDial, phone(kombi::callInfo(3)), 0);
    addText(callName(), "");
    addText("Dialling number\xe2\x80\xa6", "");
    addText("Hang up", "hangup");
    g_cur.focus = 3;
}
void callList() {
    begin(kCall, phone(kombi::callInfo(3)), kTimeoutMs);
    if (!g_call.name.empty()) addText(g_call.name, "");
    if (!g_call.number.empty() || g_call.name.empty()) addText(g_call.number.empty() ? callName() : g_call.number, "");
    addText("Hang up", "hangup");
    g_cur.focus = (unsigned)g_cur.rows.size();
}
void endedList() {
    begin(kEnded, phone(kombi::callInfo(1)), kEndedMs);
    addText(callName(), "");
    addText("Call ended", "");
}
// a command for the iPhone (nbt_carplay, plugins/carplay/link/iap2/call.c)
void command(const std::string& c) {
    touchFile(RAM3_CP_CMD ".new", (c + "\n").c_str());
    rename(RAM3_CP_CMD ".new", RAM3_CP_CMD);
    printf("[Cluster] to the iPhone: %s\n", c.c_str());
}
}  // namespace kl
}  // namespace knob
