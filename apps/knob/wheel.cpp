// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0

// nbt_knob: steering wheel keys: the roller, its push, the phone button; the radio panel's skip keys

#include "apps/knob/knob.hpp"
#include "apps/knob/call.hpp"
#include "apps/knob/cluster.hpp"
#include "apps/knob/controller.hpp"
#include "apps/knob/fifo.hpp"
#include "apps/knob/session.hpp"
#include "apps/knob/source.hpp"
#include "apps/knob/voice.hpp"
#include "apps/knob/volume.hpp"
#include "apps/knob/wheel.hpp"
#include "core/base/clock.h"
#define printf stamped

namespace knob {
unsigned g_wheelUp = 87, g_wheelDown = 88, g_wheelPush = 85;
static bool g_wheelPushDown = false;     // under g_backMx (callback thread and main loop)
static bool g_wheelPushLong = false;     // this press was long (handled), its release does nothing
static long long g_wheelPushDownMs = 0;
int g_pushLongMs = 700;
static uint16_t g_wheelLastFkt = 0;
static uint8_t g_wheelLastVal = 0;
static long long g_wheelLastMs = 0;
bool g_wheelAuxOnly = true;

bool wheelAllowed(const char* what) {
    if (!g_wheelAuxOnly || g_lastSource < 0 || g_lastSource == (int)g_auxSource) return true;
    printf("[Wheel] %s ignored: source %02X is not the Android Auto source %02X\n", what, g_lastSource, g_auxSource);
    return false;
}

// radio panel skip keys (see README.md, Radio panel skip keys); a key counts on the change to 02 / 01 only
void onPanelSkip(const nbt::most::View& m, void*) {
    static uint8_t last = 0;
    if (m.len < 1 || m.data[0] == last) return;
    last = m.data[0];
    printf("[Panel] skip key %02x\n", last);
    if (last == 2 || last == 1) kl::event(kl::kSkip, last == 2 ? 1 : -1);
}

// roller push: 01 pressed, 00 released; a short push counts on the release, a long one is wheelLongIfNeeded's
static void wheelPush(uint8_t v, long long t) {
    pthread_mutex_lock(&g_backMx);
    if (v == 1 && !g_wheelPushDown) {
        g_wheelPushDown = true;
        g_wheelPushDownMs = t;
        g_wheelPushLong = false;
        pthread_mutex_unlock(&g_backMx);
        return;
    }
    if (v != 0 || !g_wheelPushDown) { pthread_mutex_unlock(&g_backMx); return; }
    g_wheelPushDown = false;
    const bool wasLong = g_wheelPushLong;
    pthread_mutex_unlock(&g_backMx);
    if (!wasLong) kl::event(kl::kPush, 0);
}

// the roller (C30) and its push (C31)
static void wheelRoller(const nbt::most::View& m) {
    const uint8_t v = m.data[0];
    const long long t = clock_ms();
    // the same message once per HMI receiver, ~1 ms apart: take the first copy only
    if (m.fkt == g_wheelLastFkt && v == g_wheelLastVal && t - g_wheelLastMs < 40) return;
    g_wheelLastFkt = m.fkt; g_wheelLastVal = v; g_wheelLastMs = t;
    static bool seenC30 = false;
    if (m.fkt == 0xC30 && !seenC30) {
        seenC30 = true;
        printf("[Wheel] first roller status %02x after start: baseline only, no key\n", v);
        return;
    }
    if (clock_ms() < g_listUntil) {                                         // scrolling iDrive's phone list
        if (m.fkt == 0xC30) g_listUntil = clock_ms() + g_listHoldMs;
        printf("[Wheel] %s %02x: phone list open, not for the phone\n", m.fkt == 0xC30 ? "roller" : "push", v);
        return;
    }
    if (m.fkt == 0xC30) {
        if (v != 0x80 && v != 0x7e && v != 0x7f) printf("[Wheel] roller value %02x: not one step, ignored\n", v);
        if (v == 0x80 || v == 0x7e) kl::event(kl::kTurn, v == 0x7e ? 1 : -1);
    } else {
        wheelPush(v, t);
    }
}

void onWheel(const nbt::most::View& m, void*) {
    if (m.fkt == 0x512) { onVoiceButton(m); return; }                    // voice button (PTTButton1)
    if (m.fkt == 0x401) { onWheelVolume(m); return; }                    // steering wheel volume + / -
    // for every message, the roller's too: it reads telCallNow() before the C30 / C31 filter below
    if (wheelPhoneKey(m)) return;
    if (m.len < 1 || (m.fkt != 0xC30 && m.fkt != 0xC31)) return;
    wheelRoller(m);
}

void wheelLongIfNeeded() {
    pthread_mutex_lock(&g_backMx);
    const bool go = g_wheelPushDown && !g_wheelPushLong && clock_ms() - g_wheelPushDownMs >= g_pushLongMs;
    if (go) g_wheelPushLong = true;
    pthread_mutex_unlock(&g_backMx);
    if (go) kl::event(kl::kLong, 0);
}
}  // namespace knob
