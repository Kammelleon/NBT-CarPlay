// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0

// nbt_knob: the Bluetooth unit (FBlock 54): selection requests, its answers and the car's own address

#include "apps/knob/knob.hpp"
#include "apps/knob/bluetooth.hpp"
#include "apps/knob/controller.hpp"
#include "apps/knob/fifo.hpp"
#include "core/base/clock.h"
#define printf stamped

namespace knob {
void btSend(nbt::most::Client& most, const uint8_t a[6], unsigned sel, bool off) {
    const unsigned handle = btNextHandle();
    nbt::most::Msg m;
    m.txType = 0; m.varTag = 1; m.varVal = 0;
    m.dst = (uint16_t)g_btUnit; m.src = (uint16_t)most.deviceId(); m.fblock = 0x54; m.inst = 0x00; m.fkt = 0xC13;
    m.opType = 0x6;
    m.hdrTag = 0xFFFFu;
    const uint8_t d[9] = { (uint8_t)(handle >> 8), (uint8_t)handle, a[0], a[1], a[2], a[3], a[4], a[5], (uint8_t)sel };
    m.data.assign(d, d + 9);
    if (sel != g_btReqSel || off != g_btReqOff || memcmp(a, g_btReqAddr, 6)) g_btFails = 0;   // new, not a retry
    memcpy(g_btReqAddr, a, 6); g_btReqSel = sel; g_btReqOff = off; g_btSentMs = clock_ms();
    pthread_mutex_lock(&g_btMx);
    g_btHandle = handle; g_btResult = 0;
    pthread_mutex_unlock(&g_btMx);
    const bool ok = most.send(m);
    printf("[BT] %02x:%02x:%02x:%02x:%02x:%02x Audio %s%s (selection %02X, handle %04X): %s\n", a[0], a[1], a[2], a[3],
           a[4], a[5], off ? "off" : "on", off && !sel ? ", telephone off" : "", sel, handle, ok ? "sent" : "FAILED");
}

// iDrive's own device menu request (op 6 from another device): the driver's choice
static bool idriveDeviceMenu(const nbt::most::View& m) {
    if (m.op == 0x6 && m.fkt == 0xC13 && m.len >= 9 && g_selfDev && m.src != g_selfDev) {
        pthread_mutex_lock(&g_btMx);
        memcpy(g_btUserAddr, m.data + 2, 6);
        g_btUserSel = m.data[8];
        g_btUserNew = true;
        pthread_mutex_unlock(&g_btMx);
        printf("[BT] iDrive's device menu (from %04X): %02x:%02x:%02x:%02x:%02x:%02x selection %02X\n", m.src,
               m.data[2], m.data[3], m.data[4], m.data[5], m.data[6], m.data[7], m.data[8]);
        return true;
    }
    return false;
}

// BD_Address: the car's own address, once (under g_btMx)
static void btOwnAddress(const nbt::most::View& m) {
    char a[24];
    snprintf(a, sizeof(a), "%02X:%02X:%02X:%02X:%02X:%02X\n", m.data[0], m.data[1], m.data[2], m.data[3], m.data[4],
             m.data[5]);
    if (FILE* f = fopen(kBtOwn, "w")) { fputs(a, f); fclose(f); }
    char kept[24] = "";
    if (FILE* f = fopen(kBtOwnKept, "r")) { if (!fgets(kept, sizeof(kept), f)) kept[0] = 0; fclose(f); }
    if (strcmp(kept, a)) if (FILE* f = fopen(kBtOwnKept, "w")) { fputs(a, f); fclose(f); }
    printf("[BT] the car's own Bluetooth address %02X:%02X:%02X:%02X:%02X:%02X (for CarPlay's bluetoothIDs)\n",
           m.data[0], m.data[1], m.data[2], m.data[3], m.data[4], m.data[5]);
}

// everything from FBlock 54 inst 00: 204C's answer to our request (ResultAck D {handle}, or an error 9 / F), any
// other message from 204C marks it up; our own request comes back too (op 6): ignored
void onBtUnit(const nbt::most::View& m, void*) {
    if ((m.op == 0xC || m.op == 0xD) && m.src >= 0x2000 && m.src <= 0x2FFF && (!g_btUnitKnown || m.src != g_btUnit)) {
        printf("[BT] the Bluetooth unit is at %04X (54/00 fkt %03X op %X)%s\n", m.src, (unsigned)m.fkt, m.op,
               g_btUnitKnown ? ", moved" : "");
        g_btUnit = m.src;
        g_btUnitKnown = true;
    }
    if (idriveDeviceMenu(m)) return;   // iDrive's own
    if (m.src != g_btUnit) return;
    unsigned handle = 0;
    bool ours = false;
    pthread_mutex_lock(&g_btMx);
    g_btUnitSeen = true;
    if (m.fkt == 0xC10 && (m.op == 0xC || m.op == 0xD) && m.len >= 8) {   // the device list, to whoever asked
        if (g_btList.size() != m.len || memcmp(&g_btList[0], m.data, m.len)) {
            g_btList.assign(m.data, m.data + m.len);
            printf("[BT] device list (C10 op %X): %u bytes:", m.op, (unsigned)m.len);
            for (size_t i = 0; i < m.len && i < 48; ++i) printf(" %02x", m.data[i]);
            printf("%s\n", m.len > 48 ? " ..." : "");
        }
    }
    if (m.fkt == 0xC13 && m.len >= 2 && (m.op == 0xD || m.op == 0x9 || m.op == 0xF)) {
        handle = (unsigned)m.data[0] << 8 | m.data[1];
        ours = g_btHandle && handle == g_btHandle && g_btResult == 0;
        if (ours) g_btResult = m.op == 0xD ? 1 : -1;
    }
    if (m.fkt == 0x201 && m.op == 0xC && m.len >= 6 && !g_btOwnSeen) {   // BD_Address: the car's own address
        g_btOwnSeen = true;
        btOwnAddress(m);
    }
    if ((m.fkt == 0xC11 || m.fkt == 0xC12) && m.len >= 2 && (m.op == 0xD || m.op == 0x9 || m.op == 0xF)) {
        handle = (unsigned)m.data[0] << 8 | m.data[1];
        ours = g_btCdHandle && handle == g_btCdHandle && g_btCdResult == 0;
        if (ours) g_btCdResult = m.op == 0xD ? 1 : -1;
    }
    pthread_mutex_unlock(&g_btMx);
    if (!ours) return;
    printf("[BT] handle %04X (fkt %03X): %s", handle, (unsigned)m.fkt, m.op == 0xD ? "done" : "refused");
    for (size_t i = 2; i < m.len && i < 9; ++i) printf(" %02x", m.data[i]);
    printf("\n");
}

// main thread: Get 54/00 fkt 201 (BD_Address) from 204C until it answers, every 10 s, six times at most
void btOwnIfNeeded(nbt::most::Client& most) {
    if (most.state() != nbt::most::kUp) return;
    pthread_mutex_lock(&g_btMx);
    const bool seen = g_btOwnSeen;
    pthread_mutex_unlock(&g_btMx);
    const long long now = clock_ms();
    static long long start = 0;
    static bool searched = false, knownBefore = false;
    if (!start) start = now;
    if (g_btUnitKnown && !knownBefore) { knownBefore = true; g_btOwnAsks = 0; g_btOwnNextMs = 0; }   // ask it there
    if (!g_btUnitKnown && !searched && now - start >= 5000) {   // nothing heard: who has 54/00?
        searched = true;
        printf("[BT] nothing from the Bluetooth unit at %04X in 5 s: BD_Address asked at 2040..205F\n", g_btUnit);
        for (unsigned a = 0x2040; a <= 0x205F; ++a) {
            nbt::most::Msg q;
            q.txType = 0; q.varTag = 1; q.varVal = 0; q.hdrTag = 0xFFFFu;
            q.dst = (uint16_t)a; q.src = (uint16_t)most.deviceId(); q.fblock = 0x54; q.inst = 0x00; q.fkt = 0x201;
            q.opType = 0x1;
            most.send(q);
        }
    }
    if (seen || g_btOwnAsks >= 6 || now < g_btOwnNextMs) return;
    ++g_btOwnAsks;
    g_btOwnNextMs = now + 10000;
    nbt::most::Msg m;
    m.txType = 0; m.varTag = 1; m.varVal = 0; m.hdrTag = 0xFFFFu;
    m.dst = (uint16_t)g_btUnit; m.src = (uint16_t)most.deviceId(); m.fblock = 0x54; m.inst = 0x00; m.fkt = 0x201;
    m.opType = 0x1;
    const bool ok = most.send(m);
    printf("[BT] Get 54/00 201 BD_Address -> %04X (%d): %s\n", g_btUnit, g_btOwnAsks, ok ? "sent" : "FAILED");
}
}  // namespace knob
