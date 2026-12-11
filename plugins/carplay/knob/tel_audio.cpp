// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0

// nbt_knob: the CarPlay-only call mode: the audio manager and the ring and call focus requests

#include "core/knob/knob.hpp"
#include "plugins/carplay/knob/tel.hpp"
#define printf stamped

namespace knob {
// the CarPlay-only call mode, the car's own ring and call connections: see apps/knob/README.md, CarPlay-only call mode
const char* const kTelWant = RAM3_CP_TEL_WANT;
const char* const kTelHave = RAM3_CP_TEL_HAVE;
pthread_mutex_t g_amMx = PTHREAD_MUTEX_INITIALIZER;
int g_amReg = AM_REG_HEADER;
uint32_t g_amRegNext = 0x4e42;          // registration ids, each up a fresh one
TelFocus g_telRing = { "ring", 0x80, 0x01, 0, 0, 0, false, false, 0, 0, 0, 0 };
TelFocus g_telCall = { "call", 0x15, 0x01, 0, 0, 0, false, false, 0, 0, 0, 0 };

static uint32_t le32(const uint8_t* p) {
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

// safety rules (held focus, foreign guard, kill switch): see apps/knob/README.md, CarPlay-only call mode
const char* const kTelHeld = RAM3_CP_TEL_HELD;
const char* const kTelForeign = RAM3_CP_TEL_FOREIGN;
volatile unsigned g_telForeign = 0;     // MOST thread: the first foreign telephone connection in the table (0 none)

void onAmAttached(nbt::DsiClient*, void*) { printf("[Tel] audio manager (DMMAudioManagement) attached\n"); }
void onAmData(nbt::DsiClient*, uint32_t type, uint32_t id, uint32_t seq, const uint8_t* p, uint32_t len, void*) {
    if (id < 0x80000000u || id > 0x80000007u) return;
    const bool pair = p && len >= 4;
    const uint32_t src = pair ? le32(p) : 0;
    TelFocus* f = src == g_telRing.source ? &g_telRing : src == g_telCall.source ? &g_telCall : 0;
    if (!pair) f = g_telRing.step == 1 || g_telRing.step == 2 || g_telRing.step == 4 ? &g_telRing
                 : g_telCall.step == 1 || g_telCall.step == 2 || g_telCall.step == 4 ? &g_telCall : 0;
    const char* const what = id == 0x80000003u ? "StartAudio" : id == 0x80000004u ? "SetAudible"
                           : id == 0x80000006u ? "StopAudio" : id == 0x80000007u ? "ErrorAudio" : "info";
    printf("[Tel] %s (0x%08x, type 0x%x, seq %u) for %s%s\n", what, id, type, seq, f ? f->name : "nothing of ours",
           pair ? "" : " (no pair in it: taken for the one waiting)");
    if (!f) return;
    if (id == 0x80000003u) f->startAudio = 1;
    else if (id == 0x80000004u) f->setAudible = 1;
    else if (id == 0x80000006u) f->stopAudio = 1;
    else if (id == 0x80000007u) f->error = 1;
}

// one AudioManagement request with the pair (main thread, as the Siri requests; every send under g_amMx)
bool amSend(uint32_t req, const TelFocus& f, bool withReg, const char* what) {
    std::vector<uint8_t> p;
    nbt::DsiClient::putU32(p, f.source);
    nbt::DsiClient::putU32(p, f.sink);
    if (withReg && g_amReg == AM_REG_PAYLOAD) nbt::DsiClient::putU32(p, f.regId);
    pthread_mutex_lock(&g_amMx);
    const bool ok = g_am.attached() &&
                    g_am.sendStream(0x100u, req, p, withReg && g_amReg == AM_REG_HEADER ? f.regId : 0);
    pthread_mutex_unlock(&g_amMx);
    printf("[Tel] %s %s (%02X, %02X)%s: %s\n", what, f.name, f.source, f.sink,
           withReg && g_amReg != AM_REG_NONE ? " with the registration id" : "", ok ? "sent" : "FAILED");
    return ok;
}

bool g_nadHeld = false;                 // natp's call scenario: added, or asked and not answered
// main thread: a ring / call path is asked for or held (telIfNeeded), and when that was last so
bool g_telBusy = false;
long long g_telBusyMs = 0;

void telHeldWrite() {
    const bool ring = g_telRing.step != 0, call = g_telCall.step != 0;
    if (!ring && !call && !g_nadHeld) { unlink(kTelHeld); return; }
    if (FILE* f = fopen(kTelHeld, "w")) {
        if (ring) fputs("focus 0x80\n", f);
        if (call) fputs("focus 0x15\n", f);
        if (g_nadHeld) fputs("scenario AmxHandsfree_NAD\n", f);
        fclose(f);
    }
}
}  // namespace knob
