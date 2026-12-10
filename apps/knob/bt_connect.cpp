// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0

// nbt_knob: BTDConnectAs and BTDDisconnectAs, and the connect when no phone is the car's telephone

#include "apps/knob/knob.hpp"
#include "apps/knob/bluetooth.hpp"
#include "apps/knob/call.hpp"
#include "apps/knob/fifo.hpp"
#include "core/base/clock.h"
#define printf stamped

namespace knob {
// queue BTDConnectAs (connect true) / BTDDisconnectAs for `a` with the profile bits `mask` (01 telephone, 02 audio)
void btCdQueue(const uint8_t a[6], bool connect, unsigned mask) {
    g_btCdWant = true;
    g_btCdFkt = connect ? 0xC11 : 0xC12;
    g_btCdMask = mask & 0x07;
    memcpy(g_btCdAddr, a, 6);
    g_btCdTries = 0;
    g_btCdNextMs = clock_ms() + (connect ? 1000 : 500);   // after the selection has settled
}

// main thread, every loop (after btAudioIfNeeded)
void btCdIfNeeded(nbt::most::Client& most) {
    if (most.state() != nbt::most::kUp) return;
    const long long now = clock_ms();
    pthread_mutex_lock(&g_btMx);
    const unsigned pending = g_btCdHandle;
    const int result = g_btCdResult;
    if (pending && (result || now - g_btCdSentMs >= 3000)) g_btCdHandle = 0;
    pthread_mutex_unlock(&g_btMx);
    const char* what = g_btCdFkt == 0xC11 ? "BTDConnectAs" : "BTDDisconnectAs";
    if (pending) {
        if (!result && now - g_btCdSentMs < 3000) return;
        if (result == 1) {
            if (g_btCdFkt == 0xC12) g_btDiscDone = true;
            g_btCdWant = false;
            return;
        }
        if (++g_btCdTries >= 36) {
            printf("[BT] %s %02X: %s 36 times (3 min), given up\n", what, g_btCdMask, result ? "refused" : "no answer");
            g_btCdWant = false;
            return;
        }
        g_btCdNextMs = now + 2000;   // with the 3 s wait for the answer: every 5 s
    }
    if (!g_btCdWant || now < g_btCdNextMs) return;
    const unsigned handle = btNextHandle();
    const uint8_t* a = g_btCdAddr;
    nbt::most::Msg m;
    m.txType = 0; m.varTag = 1; m.varVal = 0;
    m.dst = (uint16_t)g_btUnit; m.src = (uint16_t)most.deviceId(); m.fblock = 0x54; m.inst = 0x00;
    m.fkt = (uint16_t)g_btCdFkt;
    m.opType = 0x6;
    m.hdrTag = 0xFFFFu;
    const uint8_t d[9] = { (uint8_t)(handle >> 8), (uint8_t)handle, a[0], a[1], a[2], a[3], a[4], a[5],
            (uint8_t)g_btCdMask };
    m.data.assign(d, d + 9);
    pthread_mutex_lock(&g_btMx);
    g_btCdHandle = handle; g_btCdResult = 0;
    pthread_mutex_unlock(&g_btMx);
    g_btCdSentMs = now;
    const bool ok = most.send(m);
    printf("[BT] %02x:%02x:%02x:%02x:%02x:%02x %s %02X (%s, handle %04X): %s\n", a[0], a[1], a[2], a[3], a[4], a[5],
           what, g_btCdMask,
           g_btCdFkt == 0xC11 ? "connected: the driver's selection, no phone was the car's telephone"
           : "Maintain Bluetooth off: disconnected during CarPlay",
           handle, ok ? "sent" : "FAILED");
}

// main thread, every loop: after a give-back, the phone of kBtUser connected when no phone is the car's telephone
void btEnsureIfNeeded(nbt::most::Client& most) {
    if (!g_btAudio || most.state() != nbt::most::kUp) return;
    pthread_mutex_lock(&g_btMx);
    const bool userNew = g_btUserNew;
    uint8_t ua[6];
    memcpy(ua, g_btUserAddr, 6);
    const unsigned usel = g_btUserSel;
    g_btUserNew = false;
    pthread_mutex_unlock(&g_btMx);
    if (userNew) {   // the driver's own choice: kept, and the give-back of a session running now goes to it
        writeBtUser(ua, usel, "chosen in iDrive");
        if (g_btOff && !memcmp(g_btOffAddr, ua, 6)) g_btOffSel = usel & 0x17;
        if (g_btOn && !memcmp(g_btOnAddr, ua, 6) && (usel & 0x17)) g_btOnSel = usel & 0x17;
    }
    const long long now = clock_ms();
    if (!g_btEnsureAt || now < g_btEnsureAt) return;
    uint8_t tmp[6];
    if (g_btOn || g_btOff) { g_btEnsureAt = now + 2000; return; }        // a give-back / a session holds the phone
    if (g_telMode && readBtAddr(kBtOff, tmp)) { g_btEnsureAt = 0; return; }   // CarPlay-only: disconnected meanwhile
    uint8_t a[6];
    unsigned sel = 0;
    if (!readBtUser(a, &sel)) { g_btEnsureAt = 0; return; }
    if (!(sel & 0x03)) {
        g_btEnsureAt = 0; printf("[BT] the driver's selection %02X: nothing to connect\n", sel); return;
    }
    if (!g_btEnsureAskMs) { g_btEnsureAskMs = now; telAsk(most); return; }
    bool known = false;
    const bool connected = carPhoneConnected(&known);
    if (!known && now - g_btEnsureAskMs < 2000) return;                    // the answers are on their way
    g_btEnsureAt = 0;
    g_btEnsureAskMs = 0;
    if (connected) { printf("[BT] a phone is the car's telephone: no connect needed\n"); return; }
    printf("[BT] no phone is the car's telephone%s: %02x:%02x:%02x:%02x:%02x:%02x connected (%02X)\n",
           known ? "" : " (not known)", a[0], a[1], a[2], a[3], a[4], a[5], sel & 0x03);
    btCdQueue(a, true, sel & 0x03);
}
}  // namespace knob
