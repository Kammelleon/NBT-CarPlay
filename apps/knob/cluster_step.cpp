// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0

// nbt_knob: the instrument cluster's lists: the iPhone's call, the HMI's notifications, the main step

#include "apps/knob/knob.hpp"
#include "apps/knob/call.hpp"
#include "apps/knob/cluster.hpp"
#include "apps/knob/fifo.hpp"
#include "apps/knob/session.hpp"
#include "core/base/clock.h"
#define printf stamped

namespace knob {
namespace kl {
// the iPhone's call (nbt_carplay's /fs/ram3/nbt-cp-call: "status direction", number, name), CarPlay-only call mode
static void callPoll(nbt::most::Client& most) {
    std::string s;
    Call c;
    c.st = c.dir = 0;
    if (readText(RAM3_CP_CALL, s)) {
        const std::vector<std::string> l = split(s, '\n');
        if (sscanf(l[0].c_str(), "%d %d", &c.st, &c.dir) != 2) c.st = c.dir = 0;
        if (l.size() > 1) c.number = l[1];
        if (l.size() > 2) c.name = l[2];
    }
    if (c.st == g_call.st && c.number == g_call.number && c.name == g_call.name) return;
    const int was = g_call.st;
    const bool sameState = c.st == was;
    const bool newText = c.number != g_call.number || c.name != g_call.name;
    g_call = c;
    const bool dialling = c.st == 1 || (c.st == 3 && c.dir != 1);
    if (c.st == 2) {
        ringList();
        show(most, sameState ? "caller known" : "ringing");
    } else if (dialling) {
        dialList();
        show(most, sameState ? "callee known" : "dialling");
    } else if (c.st >= 3 && c.st <= 5) {
        const bool fresh = !(was >= 3 && was <= 5) || (was == 3 && c.dir != 1);
        if (fresh || (newText && g_cur.kind == kCall)) { callList(); show(most, fresh ? "call up" : "caller known"); }
    } else if (was >= 1 && was <= 5) {
        endedList();
        show(most, "call over");
    }
}

static void subscribe(nbt::most::Client& most, bool set) {
    const uint16_t me = (uint16_t)most.deviceId();
    for (unsigned dev = 0x2020; dev <= 0x202F; ++dev) {
        if (!set && g_hmiDev && dev != g_hmiDev) continue;
        nbt::most::Msg m;
        m.txType = 0; m.varTag = 1; m.varVal = 0; m.hdrTag = 0xFFFFu;
        m.dst = (uint16_t)dev; m.src = me; m.fblock = 0xCA; m.inst = 0x00; m.fkt = 0x001; m.opType = 0x0;
        const uint8_t d[3] = { (uint8_t)(set ? 0x00 : 0x02), (uint8_t)(me >> 8), (uint8_t)me };
        m.data.assign(d, d + 3);
        most.send(m);
        usleep(20000);
    }
    printf("[Cluster] notification %s for the HMI's cluster lists (FBlock CA)\n", set ? "set" : "cleared");
}

// the shown list: closed, refreshed for a new title, or shown again over the HMI's own
static void upkeep(nbt::most::Client& most, long long now, long long hmi) {
    if (g_cur.kind == kNone) return;
    if (!sessionRunning()) { close(most, "no session"); return; }
    if ((g_cur.kind == kRing && g_call.st != 2) || (g_cur.kind == kDial && !(g_call.st == 1 || g_call.st == 3))) {
        close(most, "call state");
        return;
    }
    if (g_cur.until && now >= g_cur.until) { close(most, "time"); return; }
    if (g_cur.kind == kMedia && now - g_titlePollMs >= 300) {
        g_titlePollMs = now;
        if (shownTitle() != g_title) {
            const long long until = g_cur.until;
            mediaList(g_cur.focus);
            g_cur.until = until;
            show(most, "title");
            return;
        }
    }
    if (hmi > g_cur.sentMs && now - hmi >= kHmiAfterMs) { show(most, "again, over the HMI's"); return; }
    if (g_cur.againAt && now >= g_cur.againAt) { g_cur.againAt = 0; show(most, "again, after the HMI's own"); return; }
    if (g_cur.lateAt && now >= g_cur.lateAt) { g_cur.lateAt = 0; show(most, "again, after the HMI's close"); }
}

void step(nbt::most::Client& most) {
    if (most.state() != nbt::most::kUp) { g_subscribeAt = 0; return; }
    Event q[32];
    int n;
    long long hmi;
    bool heard;
    pthread_mutex_lock(&g_mx);
    n = g_qn;
    for (int i = 0; i < n; ++i) q[i] = g_q[i];
    g_qn = 0;
    hmi = g_hmiMs;
    heard = g_hmiHeard;
    pthread_mutex_unlock(&g_mx);
    const long long now = clock_ms();
    // the HMI's notifications: asked for until it answers (it sends its lists' state at once), again every 10 s; asked
    // once at start, its "Connect telephone" stayed over ours
    if (!heard && now >= g_subscribeAt) {
        if (g_subscribeAt) printf("[Cluster] the HMI has not answered the notification request yet: again\n");
        subscribe(most, true);
        g_subscribeAt = now + kSubscribeMs;
    }
    const bool phoneMode = telModeOn() && sessionRunning() && carPlaySession();
    if (now - g_callPollMs >= 150) {
        g_callPollMs = now;
        if (phoneMode) callPoll(most);
        else if (g_call.st || !g_call.number.empty()) { g_call = Call(); g_call.st = g_call.dir = 0; }
    }
    for (int i = 0; i < n; ++i) {
        if (q[i].ev == kTurn) onTurn(most, q[i].arg);
        else if (q[i].ev == kPush) onPush(most);
        else if (q[i].ev == kLong) onLong(most);
        else if (q[i].ev == kSkip) onSkip(q[i].arg);
        else if (q[i].ev == kPhone && phoneMode) onPhone(most);
    }
    upkeep(most, now, hmi);
}

void finish(nbt::most::Client& most) {
    if (most.state() != nbt::most::kUp) return;
    close(most, "end");
    subscribe(most, false);
}
}  // namespace kl
}  // namespace knob
