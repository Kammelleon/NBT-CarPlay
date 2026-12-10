// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0

// nbt_knob: the source master's connection table: the main source, the pause on leaving and the play on return

#include "apps/knob/knob.hpp"
#include "apps/knob/call.hpp"
#include "apps/knob/fifo.hpp"
#include "apps/knob/handsfree.hpp"
#include "apps/knob/prompt.hpp"
#include "apps/knob/session.hpp"
#include "apps/knob/source.hpp"
#include "apps/knob/tel.hpp"
#include "apps/knob/voice.hpp"
#define printf stamped

namespace knob {
unsigned g_auxSource = 0xBB;
int g_lastSource = -1;          // -1 unknown until the first status, -2 no main source (empty table)
bool g_auxPause = true, g_auxResume = true;
bool g_wePaused = false;        // the last pause came from us (resume only then)
long long g_auxLeftMs = -100000; // when onSource paused on source leave (under g_auxMx)
pthread_mutex_t g_auxMx = PTHREAD_MUTEX_INITIALIZER;

// main audio sources: the connection IDs of category 01 in HmiMain3D's connection table; none = -2, see README.md,
// Main audio sources
const uint16_t kMainSources[] = {
    0x001, 0x068, 0x062, 0x018, 0x020, 0x024, 0x027, 0x028, 0x086, 0x01b, 0x050, 0x053, 0x04d, 0x080, 0x07d,
    0x077, 0x09a, 0x09d, 0x0a0, 0x0b4, 0x0bb, 0x0be, 0x123, 0x0c1, 0x122, 0x1b0, 0x1b3, 0x088, 0x0c7, 0x150,
    0x153, 0x156, 0x159, 0x0ea, 0x0fc, 0x0ed, 0x0fd, 0x0f0, 0x0fe, 0x0f3, 0x0f6, 0x0f9, 0x1d0, 0x1d3, 0x1d6,
    0x0df, 0x100, 0x109, 0x110, 0x119, 0x124, 0x127, 0x12a, 0x12d, 0x200, 0x209, 0x20f, 0x212, 0x10c, 0x11c,
    0x20c, 0x2a0, 0x2a3, 0x166, 0x169, 0x16c, 0x16f, 0x071, 0x220, 0x221
};
bool isMainSource(unsigned id) {
    for (size_t i = 0; i < sizeof(kMainSources) / sizeof(kMainSources[0]); ++i)
        if (kMainSources[i] == id) return true;
    return false;
}
int g_prevMain = -1;            // the last real main source (for "AUX chosen", which must look past an empty table)

void onSource(const nbt::most::View& m, void*) {
    if (m.fkt != 0xC03 || m.len < 2) return;
    // {00 00} then per connection {id hi, id lo, state}: state 00 playing, 04 muted by an interrupting connection
    int s = -2, aux = -1, other = -1, call = -1;
    bool interrupting = false, micBusy = false, ring093 = false, call090 = false;
    unsigned foreign = 0;   // the CarPlay-only call mode's guard: a telephone connection not ours
    for (size_t i = 2; i + 2 < (size_t)m.len && i < 2 + 3 * 8; i += 3) {
        const unsigned id = (unsigned)m.data[i] << 8 | m.data[i + 1];
        // our own ring / call connection (the CarPlay-only call mode): no call of the car's own, not interrupting
        const bool ours = (id == 0x093 && g_telRing.ours) || (id == 0x090 && g_telCall.ours);
        if (id == 0x093) ring093 = true;
        if (id == 0x090) call090 = true;
        if (id == g_auxSource && aux < 0) aux = m.data[i + 2];
        if (s == -2 && isMainSource(id)) s = (int)id;
        if (other < 0 && !isMainSource(id)) other = (int)id;
        if (call < 0 && isCallConnection(id) && !ours) call = (int)id;
        if (isBmwMicConnection(id)) micBusy = true;
        if (isBmwMicConnection(id) && !ours && !foreign) foreign = id;
        if (!isMainSource(id) && id != 0xb8 && id != g_auxSource && !ours) interrupting = true;
    }
    g_telForeign = foreign;
    g_telRing.inTable = ring093;
    g_telCall.inTable = call090;
    static uint8_t lastTable[24];
    static size_t lastLen = 0;
    const size_t n = m.len - 2 < sizeof(lastTable) ? m.len - 2 : sizeof(lastTable);
    if (n != lastLen || memcmp(lastTable, m.data + 2, n)) {       // every change, for calls and announcements
        memcpy(lastTable, m.data + 2, n);
        lastLen = n;
        printf("[Source] table:");
        for (size_t i = 0; i < n; ++i) printf(" %02x", lastTable[i]);
        printf("\n");
    }
    g_bmwMicBusy = micBusy;
    voiceSourceState(aux, other, m);
    callState(call, interrupting);
    if (s == g_lastSource) return;                        // the same status once per receiver
    const int prev = g_lastSource;
    g_lastSource = s;
    printf("[Source] %02X -> %02X (table:", prev < 0 ? 0xFF : prev, s < 0 ? 0xFF : s);
    for (size_t i = 2; i < m.len && i < 26; ++i) printf(" %02x", m.data[i]);
    printf(")\n");
    if (FILE* f = fopen(kSourceFile, "w")) {               // for the session's prompt routing (aa_media_out)
        if (s >= 0) fprintf(f, "%04x\n", s); else fputs("none\n", f);
        fclose(f);
    }
    // kOutWant is cleared once C03 confirms f3, f3 is left, or another source is chosen
    if (s == (int)g_auxSource || (prev == (int)g_auxSource && s != (int)g_auxSource)
        || (s >= 0 && s != (int)g_auxSource))
        clearOutWant();
    const int prevMain = g_prevMain;
    if (s >= 0) g_prevMain = s;
    // AUX chosen in iDrive while a session runs (not our own request of the last 3 s): show request to the HMI plugin;
    // NBT_AUX_OPENS_AA=0 switches it off
    if (g_auxOpensAa && prevMain >= 0 && prevMain != (int)g_auxSource && s == (int)g_auxSource &&
        nowMs() - g_ourSourceRequestMs > 3000 && sessionRunning()) {
        if (FILE* f = fopen(RAM3_SHOW, "w")) fclose(f);
        printf("[Source] AUX chosen in iDrive: Android Auto to the front (show request)\n");
    }
    if (!g_auxPause || prev == -1) return;                // -1: the first status after start, nothing changed
    if (nowMs() - g_callBackMs < 3000) return;            // our own switch back after a CarPlay call: no pause
    if (prev == (int)g_auxSource && s != (int)g_auxSource) {
        const int st = mediaState();
        const bool paused = sessionRunning() && st != 3;   // already paused: nothing to do, nothing to resume
        pthread_mutex_lock(&g_auxMx);
        g_wePaused = paused;
        if (paused) g_auxLeftMs = nowMs();
        pthread_mutex_unlock(&g_auxMx);
        printf("[Source] Android Auto source %02X left, phone media state %d\n", g_auxSource, st);
        if (paused) { wheelKeyLine(85, 1, "AUX_LEFT_PAUSE"); wheelKeyLine(85, 0, "AUX_LEFT_PAUSE"); }
    } else if (s == (int)g_auxSource) {
        pthread_mutex_lock(&g_auxMx);
        const bool wasPaused = g_wePaused;
        g_wePaused = false;
        pthread_mutex_unlock(&g_auxMx);
        if (wasPaused) {
            const int st = mediaState();
            printf("[Source] back on the Android Auto source %02X, phone media state %d\n", g_auxSource, st);
            if (g_auxResume && sessionRunning() && st != 2 && !noPlayInCall("AUX_BACK_PLAY")) {
                const unsigned key = carPlaySession() ? 126 : 85;
                wheelKeyLine(key, 1, "AUX_BACK_PLAY");
                wheelKeyLine(key, 0, "AUX_BACK_PLAY");
            }
        }
    }
}
}  // namespace knob
