// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0

// nbt_knob: the CarPlay-only call mode: what nbt_carplay wants, our answer, what an earlier run left held

#include "apps/knob/knob.hpp"
#include "apps/knob/fifo.hpp"
#include "apps/knob/handsfree.hpp"
#include "apps/knob/tel.hpp"
#include "core/base/clock.h"
#define printf stamped

namespace knob {
// at the start: what a nbt_knob before us left held (kTelHeld), released once the DSI clients are attached
static int g_telCleanup = 0;                   // 1 focus 0x80, 2 focus 0x15, 4 scenario
static long long g_telCleanupSince = 0;
void telCleanupLoad() {
    char line[64];
    FILE* f = fopen(kTelHeld, "r");
    if (!f) return;
    while (fgets(line, sizeof(line), f)) {
        if (!strncmp(line, "focus 0x80", 10)) g_telCleanup |= 1;
        else if (!strncmp(line, "focus 0x15", 10)) g_telCleanup |= 2;
        else if (!strncmp(line, "scenario", 8)) g_telCleanup |= 4;
    }
    fclose(f);
    g_telCleanupSince = clock_ms();
    printf("[Tel] left held by an earlier run: %s%s%s\n", g_telCleanup & 1 ? "ring focus " : "",
           g_telCleanup & 2 ? "call focus " : "", g_telCleanup & 4 ? "AmxHandsfree_NAD" : "");
}
// true while it is still to be done (nothing new is asked meanwhile)
bool telCleanupStep() {
    if (!g_telCleanup) return false;
    if (g_telCleanup & 3 && g_am.attached()) {
        if (g_telCleanup & 1) amSend(3, g_telRing, false, "ReleaseFocus (left over)");
        if (g_telCleanup & 2) amSend(3, g_telCall, false, "ReleaseFocus (left over)");
        g_telCleanup &= ~3;
    }
    if (g_telCleanup & 4 && g_hf.attached()) {
        hfSendScenario(4, "AmxHandsfree_NAD", true, "left over");
        g_telCleanup &= ~4;
    }
    if (g_telCleanup && clock_ms() - g_telCleanupSince > 30000) {
        printf("[Tel] left-over release: the DSI clients not attached in 30 s, given up\n");
        g_telCleanup = 0;
    }
    if (!g_telCleanup) unlink(kTelHeld);
    return g_telCleanup != 0;
}

// the answer carries the counter of the want it answers (g_telWantN), so nbt_carplay never takes an answer left over
// from an earlier request (a "call ok" of the last call) for one to its new request
static unsigned long g_telWantN = 0;
void telHave(const char* line) {
    static char last[32] = "";
    static unsigned long lastN = ~0ul;
    if (!strcmp(last, line) && lastN == g_telWantN) return;
    if (strcmp(last, line)) printf("[Tel] -> nbt_carplay: %s\n", line);
    snprintf(last, sizeof(last), "%s", line);
    lastN = g_telWantN;
    if (FILE* f = fopen(kTelHave, "w")) { fprintf(f, "%s %lu\n", line, g_telWantN); fclose(f); }
}

// what nbt_carplay wants now: "ring", "scenario", "call" or "" (none, or it stopped refreshing it)
std::string telWant() {
    static std::string last;
    static unsigned long counter = ~0ul;
    static long long movedMs = 0;
    char b[48] = "", what[16] = "";
    unsigned long n = 0;
    if (FILE* f = fopen(kTelWant, "r")) {
        if (!fgets(b, sizeof(b), f)) b[0] = 0;
        fclose(f);
    }
    if (sscanf(b, "%15s %lu", what, &n) != 2) what[0] = 0;
    const long long now = clock_ms();
    if (n != counter || what != last) { counter = n; last = what; movedMs = now; }
    if (what[0]) g_telWantN = n;
    if (what[0] && now - movedMs >= 3000) {
        static bool told = false;
        if (!told) { told = true; printf("[Tel] %s: nbt_carplay stopped asking (3 s): as none\n", what); }
        return std::string();
    }
    return what;
}

bool g_telFailed = false;               // the last want failed: nothing again until it changes
// natp's call scenario AmxHandsfree_NAD, answered 0 within 5 s = added; not AmxHandsfreeRefCh_NAD (its echo reference
// is flat without that connection). Removed after the call focus is down, if the add was answered 0 or not at all
bool g_nadOk = false;                   // answered 0
long long g_nadAskedMs = 0;

void nadRemove(const char* why) {
    if (!g_nadHeld) return;
    hfSendScenario(4, kNadScenario, true, why);
    g_nadHeld = g_nadOk = false;
    g_nadAdd = -2;
    telHeldWrite();
}
}  // namespace knob
