// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0

// nbt_knob: is a phone connected to the car's telephone (FBlock 50)

#include "apps/knob/knob.hpp"
#include "apps/knob/call.hpp"
#include "apps/knob/fifo.hpp"
#include "apps/knob/session.hpp"
#include "core/base/clock.h"
#define printf stamped

namespace knob {
// is a phone connected to the car's telephone (FBlock 50 fkt 700)? see README.md, The car's telephone
// g_telConn per instance 1, 2: -1 no answer yet, -2 error (no such instance), else
static volatile int g_telConn[3] = { -1, -1, -1 };
volatile int g_telLive[3] = { -1, -1, -1 };   // latest PhoneConnectionStatus (not cleared by telAsk)
static long long g_telAskMs = 0;
static bool g_telNotifyAsk = true;
static unsigned g_telNotifyUnit = 0;
static long long g_telPollNext = 0;
// a phone is the car's telephone: any instance non-zero; *known once both instances have answered (or erred)
bool carPhoneConnected(bool* known) {
    *known = g_telConn[1] != -1 && g_telConn[2] != -1;
    return g_telConn[1] > 0 || g_telConn[2] > 0;
}
// latest known telephone connection in iDrive (for "TEL opens Phone app when no telephone in iDrive")
bool idriveTelephoneConnected() {
    return g_telLive[1] > 0 || g_telLive[2] > 0;
}
// the telephone unit's address, learned as the Bluetooth unit's (g_btUnit): 204E until a server message on 50/xx
static volatile unsigned g_telUnit = 0x204E;
void onTelephone(const nbt::most::View& m, void*) {
    if ((m.op == 0xC || m.op == 0xD) && m.src >= 0x2000 && m.src <= 0x2FFF && m.src != g_telUnit) {
        printf("[Tel] the telephone unit is at %04X (50/%02X fkt %03X op %X)\n", m.src, m.inst, (unsigned)m.fkt, m.op);
        g_telUnit = m.src;
    }
    if (m.src != g_telUnit || m.fkt != 0x700 || m.inst < 1 || m.inst > 2) return;
    int val;
    if (m.op == 0xC && m.len >= 1) val = m.data[0];
    else if (m.op == 0xF || m.op == 0x9) val = -2;
    else return;
    const int prevConn = g_telConn[m.inst];
    const int prevLive = g_telLive[m.inst];
    g_telConn[m.inst] = val;
    g_telLive[m.inst] = val;
    if (prevConn == -1 || val != prevLive)
        printf("[Tel] 50/%02X PhoneConnectionStatus: %s %02x\n", m.inst, m.op == 0xC ? "status" : "error",
               m.len >= 1 ? m.data[0] : 0);
}
// main thread: subscribe to 50/01..02 PhoneConnectionStatus on link up; during a session with TEL forwarding on also
// poll every 10 s, in case 50/xx pushes nothing; keeps g_telLive fresh without touching g_telConn
void telStatusIfNeeded(nbt::most::Client& most) {
    if (most.state() != nbt::most::kUp) { g_telNotifyAsk = true; return; }
    const unsigned unit = g_telUnit;
    const uint16_t me = (uint16_t)most.deviceId();
    if (!me) return;
    const long long now = clock_ms();
    if (g_telNotifyAsk || unit != g_telNotifyUnit) {
        g_telNotifyAsk = false;
        g_telNotifyUnit = unit;
        g_telPollNext = now + 10000;
        bool ok = true;
        for (uint8_t inst = 1; inst <= 2; ++inst) {
            nbt::most::Msg m;
            m.txType = 0; m.varTag = 1; m.varVal = 0; m.hdrTag = 0xFFFFu;
            m.dst = (uint16_t)unit; m.src = me; m.fblock = 0x50; m.inst = inst; m.fkt = 0x001; m.opType = 0x0;
            const uint8_t reg[5] = { 0x01, (uint8_t)(me >> 8), (uint8_t)me, 0x07, 0x00 };
            m.data.assign(reg, reg + 5);
            ok = most.send(m) && ok;
            m.fkt = 0x700; m.opType = 0x1; m.data.clear();
            ok = most.send(m) && ok;
        }
        printf("[Tel] PhoneConnectionStatus notification + Get to 50/01..02 at %04X: %s\n", unit,
               ok ? "sent" : "FAILED");
        return;
    }
    if (now >= g_telPollNext && now - g_telAskMs >= 3000 && sessionRunning() && access(kTelToCp, F_OK) == 0 &&
        access(RAM3_HMI_DOWN, F_OK) != 0) {
        g_telPollNext = now + 10000;
        for (uint8_t inst = 1; inst <= 2; ++inst) {
            nbt::most::Msg m;
            m.txType = 0; m.varTag = 1; m.varVal = 0; m.hdrTag = 0xFFFFu;
            m.dst = (uint16_t)unit; m.src = me; m.fblock = 0x50; m.inst = inst; m.fkt = 0x700; m.opType = 0x1;
            most.send(m);
        }
    }
}
void telAsk(nbt::most::Client& most) {
    g_telConn[1] = g_telConn[2] = -1;
    g_telAskMs = clock_ms();
    for (uint8_t inst = 1; inst <= 2; ++inst) {
        nbt::most::Msg m;
        m.txType = 0; m.varTag = 1; m.varVal = 0; m.hdrTag = 0xFFFFu;
        m.dst = (uint16_t)g_telUnit; m.src = (uint16_t)most.deviceId(); m.fblock = 0x50; m.inst = inst; m.fkt = 0x700;
        m.opType = 0x1;
        const bool ok = most.send(m);
        printf("[Tel] Get 50/%02X PhoneConnectionStatus -> %04X: %s\n", inst, g_telUnit, ok ? "sent" : "FAILED");
    }
}
// 1 only over CarPlay, 0 a phone is connected to the car's telephone, -1 not known (yet)
int telCpOnly() {
    const int a = g_telConn[1], b = g_telConn[2];
    if (a > 0 || b > 0) return 0;
    const bool late = clock_ms() - g_telAskMs >= 1500;
    if (a == -1 && b == -1) return -1;
    if ((a == -1 || b == -1) && !late) return -1;   // one still to come
    return 1;
}
}  // namespace knob
