// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0

// nbt_knob: the iDrive controller's messages: who sends keys, its counter, our own hard key messages

#include "apps/knob/knob.hpp"
#include "apps/knob/controller.hpp"
#include "apps/knob/fifo.hpp"
#include "core/base/clock.h"
#define printf stamped

namespace knob {
pthread_mutex_t g_backMx = PTHREAD_MUTEX_INITIALIZER;
uint16_t g_ccsSrc = 0, g_ccsDst = 0;   // addresses of the controller's last C20
// how iDrive treats a C20 and why we ask for the counter: see README.md, Hold state and the controller protocol
uint16_t g_selfDev = 0;
bool g_counterKnown = false;
uint8_t g_ccsCounter = 0;              // its last counter
// our own C20 comes back with our device as its source; while one can come back, a C20 changes no address or counter
long long g_ownC20Until = 0;
const char* g_ownKey = "";   // last key sendHmiKey sent ("MENU" / "BACK")
// last E5 message (onE5 runs before CcsInput's decoder); only a key from the controller counts as the driver's
// (see README.md, Hold state and the controller protocol)
E5Msg g_e5 = {false, 0, 0, 0, 0, 0, 0, {0}};
uint16_t g_ctrlSrc = 0;   // the controller's source address, from its knob turns
int g_ctrlProto = 0;      // 1: C10 turns, C20 keys; 2: C46 turns, C47 / C4F keys

static void onC20(const nbt::most::View& m, void*) {
    if (m.len < 7) return;
    pthread_mutex_lock(&g_backMx);
    if (g_selfDev && m.dst == g_selfDev) {   // the answer to our Get: only its counter
        const bool fresh = !g_counterKnown;
        if (m.data[2] != 0xFF) { g_ccsCounter = m.data[2]; g_counterKnown = true; }
        pthread_mutex_unlock(&g_backMx);
        if (fresh) printf("[Knob] controller answered the Get (from %04X): counter %02x%s\n", m.src, m.data[2],
                          m.data[2] == 0xFF ? " (none)" : "");
        return;
    }
    const long long tm = clock_ms();
    if (m.data[2] != 0xFF && tm >= g_ownC20Until) {
        g_ccsSrc = m.src; g_ccsDst = m.dst; g_ccsCounter = m.data[2]; g_counterKnown = true;
    }
    pthread_mutex_unlock(&g_backMx);
}

// every E5 message, before CcsInput: remembered for its key events; learns the controller from its first knob turn
void onE5(const nbt::most::View& m, void* user) {
    g_e5.valid = true;
    g_e5.src = m.src; g_e5.dst = m.dst; g_e5.fkt = m.fkt; g_e5.inst = m.inst; g_e5.op = m.op;
    g_e5.len = (uint8_t)(m.len < 255 ? m.len : 255);
    memset(g_e5.d, 0, sizeof(g_e5.d));
    if (m.data) memcpy(g_e5.d, m.data, m.len < sizeof(g_e5.d) ? m.len : sizeof(g_e5.d));
    if (!g_ctrlProto && m.op == 0xC && m.data && !(g_selfDev && m.src == g_selfDev)) {
        if (m.fkt == 0xC10 && m.len >= 7 && m.data[2] != 0xFF && m.data[5] == 0x1E) g_ctrlProto = 1;
        else if (m.fkt == 0xC46 && m.len >= 5) g_ctrlProto = 2;
        if (g_ctrlProto) {
            g_ctrlSrc = m.src;
            printf("[Knob] controller: knob turns from %04X (%s): only its keys count\n", m.src,
                   g_ctrlProto == 1 ? "C10, keys in C20" : "C46, keys in C47 / C4F");
        }
    }
    if (m.inst == 0x01 && m.fkt == 0xC20 && m.op == 0xC) onC20(m, user);
}

uint8_t nextCounter(uint8_t c) { c = (uint8_t)(c + 1); return c == 0xFF ? 0 : c; }   // 0xFF = "ignore" (firmware)

// hard key message as the controller sends it; sensor bit = slot of ccs_decoder.hpp (0x01 MENU, 0x02 BACK, ...)
nbt::most::Msg hardKeyMsg(uint16_t src, uint16_t dst, uint8_t counter, bool down, uint8_t bit) {
    nbt::most::Msg m;
    m.txType = 0; m.varTag = 1; m.varVal = 0;      // as nbt_hwvideo sends
    m.dst = dst; m.src = src; m.fblock = 0xE5; m.inst = 0x01; m.fkt = 0xC20; m.opType = 0xC; m.hdrTag = 0xFFFFu;
    const uint8_t d[7] = { 0x01, 0x1D, counter, (uint8_t)(down ? 1 : 0), 0x00, 0x00, bit };
    m.data.assign(d, d + 7);
    return m;
}
// counter ff, status 3 (no change): dropped by iDrive, which marks the controller alive (see g_selfDev)
nbt::most::Msg rebaseMsg(uint16_t src, uint16_t dst) {
    nbt::most::Msg m = hardKeyMsg(src, dst, 0xFF, false, 0x00);
    m.data[3] = 0x03;
    return m;
}

uint16_t g_hmiDev = 0, g_hmiSrc = 0;   // from the controller's periodic E5/0F C06: HMI address, controller-side sender
void onE5Periodic(const nbt::most::View& m, void*) {
    pthread_mutex_lock(&g_backMx);
    g_hmiDev = m.dst; g_hmiSrc = m.src;
    pthread_mutex_unlock(&g_backMx);
}
}  // namespace knob
