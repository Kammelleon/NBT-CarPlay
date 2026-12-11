// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0

// nbt_knob: source switch requests and connection commands to the source master 100E

#include "core/knob/knob.hpp"
#include "apps/knob/fifo.hpp"
#include "core/knob/source.hpp"
#include "core/base/clock.h"
#define printf stamped

namespace knob {
static bool requestSourceNow(nbt::most::Client& most, unsigned source);
// registers (set) / clears our notification for the source status with the source master 100E
bool sourceNotification(nbt::most::Client& most, bool set) {
    const uint16_t me = (uint16_t)most.deviceId();
    nbt::most::Msg m;
    m.txType = 0; m.varTag = 1; m.varVal = 0;
    m.dst = 0x100E; m.src = me; m.fblock = 0x03; m.inst = 0x00; m.fkt = 0x001; m.opType = 0x0; m.hdrTag = 0xFFFFu;
    const uint8_t d[5] = { (uint8_t)(set ? 0x01 : 0x02), (uint8_t)(me >> 8), (uint8_t)me, 0x0C, 0x03 };
    m.data.assign(d, d + 5);
    const bool ok = most.send(m);
    printf("[Source] notification %s for %04X at 100E: %s\n", set ? "set" : "cleared", me, ok ? "sent" : "FAILED");
    return ok;
}

long long g_ourSourceRequestMs = -100000;   // our own switch request: the AUX that follows is not the driver's
long long g_callBackMs = -100000;          // our switch back after a call only over CarPlay: no "left" pause for it
int g_sourceBeforeOurSwitch = -1;          // main source before our switch to Android Auto's
bool g_auxOpensAa = true;
// one ConnectionMaster command to 100E (see README.md, Connections to the source master 100E);
// returns the handle, 0 = not sent
unsigned connectionCmd(nbt::most::Client& most, unsigned fkt, unsigned conn) {
    static unsigned handle = 0x0100;
    handle = (handle + 1) & 0xFFFF;
    if (handle < 0x0100) handle = 0x0100;                         // keep clear of the HMI's small handles
    nbt::most::Msg m;
    m.txType = 0; m.varTag = 1; m.varVal = 0;
    m.dst = 0x100E; m.src = (uint16_t)most.deviceId(); m.fblock = 0x03; m.inst = 0x00; m.fkt = (uint16_t)fkt;
    m.opType = 0x6;
    m.hdrTag = 0xFFFFu;
    const uint8_t d[4] = { (uint8_t)(handle >> 8), (uint8_t)handle, (uint8_t)(conn >> 8), (uint8_t)conn };
    m.data.assign(d, d + 4);
    return most.send(m) ? handle : 0;
}

// asks 100E to switch to `source`; for f3 it waits for the sound output first, see README.md, Connections to the
// source master 100E
const char* const kOutOpen = RAM3_OUT_OPEN;
const char* const kOutWant = RAM3_OUT_WANT;
static pthread_mutex_t g_outWantMx = PTHREAD_MUTEX_INITIALIZER;
static long long g_auxPendingSince = 0;
static long long g_outWantSince = 0;
void clearOutWant() {
    pthread_mutex_lock(&g_outWantMx);
    const bool had = g_auxPendingSince != 0 || g_outWantSince != 0;
    g_auxPendingSince = 0;
    g_outWantSince = 0;
    pthread_mutex_unlock(&g_outWantMx);
    if (had || access(kOutWant, F_OK) == 0) unlink(kOutWant);
}
bool requestSource(nbt::most::Client& most, unsigned source) {
    if (source == g_auxSource && g_auxSource == 0xF3) {
        if (FILE* f = fopen(kOutWant, "w")) fclose(f);
        pthread_mutex_lock(&g_outWantMx);
        g_outWantSince = clock_ms();
        if (access(kOutOpen, F_OK) != 0) {
            const bool first = g_auxPendingSince == 0;
            if (first) g_auxPendingSince = g_outWantSince;
            pthread_mutex_unlock(&g_outWantMx);
            if (first) printf("[Source] switch to %02X waits for the sound output to open\n", source);
            return true;
        }
        g_auxPendingSince = 0;
        pthread_mutex_unlock(&g_outWantMx);
        return requestSourceNow(most, source);
    }
    clearOutWant();
    return requestSourceNow(most, source);
}
void auxPendingIfNeeded(nbt::most::Client& most) {
    const long long now = clock_ms();
    bool fire = false, open = false, expireWant = false;
    pthread_mutex_lock(&g_outWantMx);
    if (g_auxPendingSince) {
        open = access(kOutOpen, F_OK) == 0;
        if (open || now - g_auxPendingSince >= 3000) {
            g_auxPendingSince = 0;
            fire = true;
        }
    }
    if (g_outWantSince && now - g_outWantSince >= 3000) {
        g_outWantSince = 0;
        expireWant = true;
    }
    pthread_mutex_unlock(&g_outWantMx);
    if (fire) {
        if (!open) printf("[Source] the sound output did not open within 3 s: asking for %02X anyway\n", g_auxSource);
        requestSourceNow(most, g_auxSource);
    }
    if (expireWant) unlink(kOutWant);
}
static bool requestSourceNow(nbt::most::Client& most, unsigned source) {
    g_ourSourceRequestMs = clock_ms();
    if (source == g_auxSource && g_lastSource != (int)g_auxSource) g_sourceBeforeOurSwitch = g_lastSource;
    const unsigned handle = connectionCmd(most, 0x053, source);
    printf("[Source] switch to %02X requested (handle %04X): %s\n", source, handle, handle ? "sent" : "FAILED");
    return handle != 0;
}
}  // namespace knob
