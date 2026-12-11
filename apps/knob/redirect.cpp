// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0

// nbt_knob: MEDIA, TEL and NAV redirected to the phone's own app, and iDrive's current screen

#include "core/knob/knob.hpp"
#include "core/knob/bluetooth.hpp"
#include "apps/knob/controller.hpp"
#include "apps/knob/fifo.hpp"
#include "apps/knob/hmi_keys.hpp"
#include "apps/knob/redirect.hpp"
#include "core/knob/session.hpp"
#include "core/base/clock.h"
#define printf stamped

namespace knob {
// "Redirect these buttons": MEDIA / TEL / NAV open the phone's own app, see README.md, Redirect buttons to the phone
const char* const kRedirect = RAM3_REDIRECT;   // "<key> front|hidden": for the plugin
struct RedirectState { bool active; const char* key; long long t0, backAt; unsigned changes0, s0; bool backSent; };
static RedirectState g_rd = {false, "", 0, 0, 0, 0, false};   // under g_scrMx
static pthread_mutex_t g_scrMx = PTHREAD_MUTEX_INITIALIZER;
// iDrive's current screen (HMIControl GraphicalContext), see README.md, iDrive's current screen; under g_scrMx
static unsigned g_scrAddr = 0, g_scrInst = 0, g_scr = 0, g_scrChanges = 0;
static bool g_scrAsk = true, g_scrKnown = false;
void onScrInfo(uint32_t id, const uint8_t* p, uint32_t len, void*) {
    if (id != 0xC0000001u || len < 4) return;
    const uint32_t n = nbt::most::rdLe32(p);
    const unsigned me = g_selfDev;
    unsigned addr = 0, inst = 0;
    for (uint32_t i = 0; i < n && 4 + i * 4 + 4 <= len; ++i) {
        const unsigned a = nbt::most::rdLe16(p + 4 + i * 4), key = nbt::most::rdLe16(p + 6 + i * 4);
        if ((key >> 8) != 0xCF) continue;
        if (!addr || a == me) { addr = a; inst = key & 0xff; }
    }
    if (!addr) return;
    pthread_mutex_lock(&g_scrMx);
    if (addr != g_scrAddr || inst != g_scrInst) { g_scrAddr = addr; g_scrInst = inst; g_scrAsk = true; }
    pthread_mutex_unlock(&g_scrMx);
}
void onScrStatus(const nbt::most::View& m, void*) {
    if (g_selfDev && m.dst != g_selfDev) return;
    if (m.op != 0xC || m.fkt != 0x200 || m.len < 4) return;
    const unsigned state = (unsigned)(m.data[2] << 8 | m.data[3]);
    pthread_mutex_lock(&g_scrMx);
    if (!g_scrKnown || state != g_scr) ++g_scrChanges;
    g_scrKnown = true;
    g_scr = state;
    pthread_mutex_unlock(&g_scrMx);
}
// main thread: the notification registration and the Get, when the link (again) is up
void screenIfNeeded(nbt::most::Client& most) {
    if (most.state() != nbt::most::kUp) {
        pthread_mutex_lock(&g_scrMx); g_scrAsk = true; pthread_mutex_unlock(&g_scrMx); return;
    }
    pthread_mutex_lock(&g_scrMx);
    const bool ask = g_scrAsk && g_scrAddr && g_selfDev;
    const unsigned addr = g_scrAddr, inst = g_scrInst;
    if (ask) g_scrAsk = false;
    pthread_mutex_unlock(&g_scrMx);
    if (!ask) return;
    nbt::most::Msg m;
    m.txType = 0; m.varTag = 1; m.varVal = 0;
    m.dst = (uint16_t)addr; m.src = g_selfDev; m.fblock = 0xCF; m.inst = (uint8_t)inst; m.hdrTag = 0xFFFFu;
    m.fkt = 0x001; m.opType = 0x0;
    const uint8_t reg[5] = { 0x01, (uint8_t)(g_selfDev >> 8), (uint8_t)g_selfDev, 0x02, 0x00 };
    m.data.assign(reg, reg + 5);
    bool ok = most.send(m);
    m.fkt = 0x200; m.opType = 0x1;
    const uint8_t sel = 0;
    m.data.assign(&sel, &sel + 1);
    ok = most.send(m) && ok;
    printf("[Redirect] iDrive's screen: GraphicalContext notification + Get to CF/%02X at %04X: %s\n", inst, addr,
           ok ? "sent" : "FAILED");
}
// callback thread: a redirected key; false = not redirected (no session)
bool redirectKey(const char* key, unsigned aaKey) {
    if (!sessionRunning()) return false;
    const bool hidden = access(RAM3_HIDDEN, F_OK) == 0;
    const bool cp = carPlaySession();
    if (cp && aaKey == nbt::AAK_TEL) {
        if (FILE* f = fopen(RAM3_CP_UI, "w")) { fputs("phone\n", f); fclose(f); }
    } else {
        wheelKeyLine(aaKey, 1, "REDIRECT");
        wheelKeyLine(aaKey, 0, "REDIRECT");
    }
    if (FILE* f = fopen(kRedirect, "w")) { fprintf(f, "%s %s\n", key, hidden ? "hidden" : "front"); fclose(f); }
    pthread_mutex_lock(&g_scrMx);
    if (hidden) {
        g_rd.active = true; g_rd.key = key; g_rd.t0 = clock_ms(); g_rd.backSent = false;
        g_rd.changes0 = g_scrChanges; g_rd.s0 = g_scr;
    }
    const bool known = g_scrKnown;
    const unsigned s0 = g_scr;
    pthread_mutex_unlock(&g_scrMx);
    printf("[Redirect] %s: %s's own app; %s\n", key, cp ? "CarPlay" : "Android Auto",
           hidden ? (known ? "our page not on screen: BACK after iDrive's jump, then to the front" :
                             "our page not on screen, iDrive's screen not known: to the front") :
                    "our page on screen: the plugin sends BACK after iDrive's jump");
    if (hidden && known) printf("[Redirect]   iDrive's screen now %u\n", s0);
    return true;
}
// main thread, every 20 ms: our page not on screen after a redirected key
void redirectIfNeeded(nbt::most::Client& most) {
    pthread_mutex_lock(&g_scrMx);
    if (!g_rd.active) { pthread_mutex_unlock(&g_scrMx); return; }
    const long long now = clock_ms();
    const bool jumped = g_scrKnown && g_scrChanges != g_rd.changes0, back = g_rd.backSent;
    const bool returned = g_scrKnown && g_scr == g_rd.s0;
    const unsigned scr = g_scr;
    bool show = false, sendBack = false;
    if (!back) {
        if (jumped && g_scr != g_rd.s0) { sendBack = true; g_rd.backSent = true; g_rd.backAt = now; }
        else if (now - g_rd.t0 >= 400 || !g_scrKnown) { show = true; g_rd.active = false; }
    } else if (returned || now - g_rd.backAt >= 600) { show = true; g_rd.active = false; }
    const long long age = now - g_rd.t0;
    pthread_mutex_unlock(&g_scrMx);
    if (sendBack) {
        printf("[Redirect] iDrive jumped to screen %u after %lld ms: BACK\n", scr, age);
        sendHmiKey(most, 0x02, "BACK");
    }
    if (show) {
        if (FILE* s = fopen(RAM3_SHOW, "w")) { fputs("redirect", s); fclose(s); }
        printf("[Redirect] to the front (show request) after %lld ms%s\n", age,
               back ? (returned ? ", iDrive back on its screen" : ", 0.6 s after BACK")
               : (jumped ? "" : ", no jump seen"));
    }
}
bool telPhoneApp(const char* key) {
    if (!g_telMode || !sessionRunning() || !carPlaySession()) return false;
    const bool hidden = access(RAM3_HIDDEN, F_OK) == 0;
    if (FILE* f = fopen(RAM3_CP_UI, "w")) { fputs("phone\n", f); fclose(f); }
    if (FILE* f = fopen(RAM3_PHONE_BACK, "w")) { fputs(hidden ? "3\n" : "5\n", f); fclose(f); }
    printf("[Tel] %s: CarPlay's Phone app (not iDrive's Telephone menu), %s\n", key,
           hidden ? "CarPlay to the front" : "BACK after iDrive's jump");
    return true;
}
}  // namespace knob
