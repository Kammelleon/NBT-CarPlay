// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0

// nbt_knob: the phone's Bluetooth audio off during a CarPlay session and on again after it

#include "apps/knob/knob.hpp"
#include "apps/knob/bluetooth.hpp"
#include "apps/knob/call.hpp"
#include "apps/knob/fifo.hpp"
#include "core/base/clock.h"
#define printf stamped

namespace knob {
// the request is over (done, or taken as already so)
static void btDone() {
    if (g_telMode) {   // Maintain Bluetooth unticked: disconnected during the session (connected after it: below)
        if (g_btReqOff) {
            if (!g_btDiscDone && !(g_btCdWant && g_btCdFkt == 0xC12)) btCdQueue(g_btReqAddr, false, 0x03);
        } else
            g_btDiscDone = false;   // the session is over: the next one disconnects again
    }
    // connected if no phone is (see kBtUser)
    if (!g_btReqOff) { g_btEnsureAt = clock_ms() + 5000; g_btEnsureAskMs = 0; }
    if (g_btReqOff) {
        g_btOff = true;
        memcpy(g_btOffAddr, g_btReqAddr, 6);
        if (g_btOn && !memcmp(g_btOnAddr, g_btReqAddr, 6)) g_btOn = false;
    } else {
        if (g_btOn && !memcmp(g_btOnAddr, g_btReqAddr, 6)) g_btOn = false;
        if (g_btOff && !memcmp(g_btOffAddr, g_btReqAddr, 6)) g_btOff = false;
        if (!g_btOff) unlink(kBtRestore);
    }
}

// the last request's answer; true: still waiting for it
static bool btReplyStillPending(long long now) {
    pthread_mutex_lock(&g_btMx);
    const unsigned pending = g_btHandle;
    const int result = g_btResult;
    const bool seen = g_btUnitSeen;
    if (pending && (result || now - g_btSentMs >= 3000)) g_btHandle = 0;
    pthread_mutex_unlock(&g_btMx);
    if (pending) {
        if (!result && now - g_btSentMs < 3000) return true;                // waiting for the answer
        if (result == 1) { g_btFails = 0; btDone(); }
        else {
            ++g_btFails;
            const bool off = g_btReqOff;
            if ((seen && g_btFails >= 3) || (off && g_btFails >= 12)) {
                printf("[BT] selection %02X: %s %d times, taken as already so\n", g_btReqSel,
                       result ? "refused" : "no answer", g_btFails);
                g_btFails = 0;
                btDone();
            } else {
                printf("[BT] selection %02X: %s, again in 5 s%s\n", g_btReqSel, result ? "refused" : "no answer",
                       seen ? "" : " (204C not heard yet)");
                g_btNextMs = now + 5000;
            }
        }
    }
    return false;
}

// a CarPlay session for `want`: its Audio off, another phone's back on first
static void btSessionFor(nbt::most::Client& most, const uint8_t* want) {
    if (g_btOff && !memcmp(want, g_btOffAddr, 6)) return;                  // off already
    if (g_btOff) {                                                          // another phone first: its Audio back on
        g_btOn = true;
        memcpy(g_btOnAddr, g_btOffAddr, 6);
        g_btOnSel = g_btOffSel;
        g_btOff = false;
    }
    if (g_btOn && memcmp(g_btOnAddr, want, 6)) {
        btSend(most, g_btOnAddr, g_btOnSel ? g_btOnSel : g_btSelOn, false);
        return;
    }
    if (!g_btOn) {                                                          // its own selection, once per session
        btListSel(want);                                                    // logged only (see kBtUser)
        g_btOffSel = btUserSelFor(want);
    } else
        g_btOffSel = g_btOnSel;                                             // the same phone, still to go back
    g_btOn = false;                                                         // the same phone: off instead of on
    btWriteMarker(want, g_btOffSel);
    btSend(most, want, g_btSelOff, true);
    if (g_telMode && !g_btDiscDone && !(g_btCdWant && g_btCdFkt == 0xC12))   // with it, not after its answer
        btCdQueue(want, false, 0x03);
}

// 1 min, no session: is a phone connected? true: waiting for the answers, or left as it is
static bool btHoldAsk(nbt::most::Client& most, long long now) {
    if (!g_btHoldAskMs) { g_btHoldAskMs = now; telAsk(most); return true; }
    bool known = false;
    const bool connected = carPhoneConnected(&known);
    if (!known && now - g_btHoldAskMs < 2000) return true;                    // the answers are on their way
    g_btOnHoldUntil = 0;
    g_btHoldAskMs = 0;
    if (connected) {
        g_btOn = false;
        unlink(kBtRestore);
        printf("[BT] no CarPlay session after the start's wait, and a phone is the car's telephone: left as it is\n");
        return true;
    }
    printf("[BT] no CarPlay session after the start's wait, no phone connected%s: the driver's selection set again\n",
           known ? "" : " (not known)");
    return false;
}

// main thread, every loop
void btAudioIfNeeded(nbt::most::Client& most) {
    if (!g_btAudio || most.state() != nbt::most::kUp) return;
    const long long now = clock_ms();
    if (btReplyStillPending(now)) return;
    if (now < g_btNextMs) return;
    g_btNextMs = now + 500;
    uint8_t want[6];
    if (readBtAddr(kBtOff, want)) {                                         // a CarPlay session for `want`
        btSessionFor(most, want);
        return;
    }
    if (g_btOff) {                                                          // the session is over
        g_btOn = true;
        memcpy(g_btOnAddr, g_btOffAddr, 6);
        g_btOnSel = g_btOffSel;
        g_btOff = false;
        g_btOnHoldUntil = 0;                                                // a session ended: back now
    }
    if (g_btOn && now < g_btOnHoldUntil) return;                            // the start's leftover waits
    if (g_btOn && g_btOnHoldUntil && btHoldAsk(most, now)) return;          // 1 min, no session
    if (g_btOn) btSend(most, g_btOnAddr, g_btOnSel ? g_btOnSel : g_btSelOn, false);
}
}  // namespace knob
