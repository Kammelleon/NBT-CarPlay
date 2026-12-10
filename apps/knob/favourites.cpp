// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0

// nbt_knob: a session that starts: the favourite button, Resume playback and the show request

#include "apps/knob/knob.hpp"
#include "apps/knob/call.hpp"
#include "apps/knob/controller.hpp"
#include "apps/knob/favourites.hpp"
#include "apps/knob/fifo.hpp"
#include "apps/knob/source.hpp"
#include "core/base/clock.h"
#define printf stamped

namespace knob {
static nbt::most::Msg favMsg(uint16_t src, uint16_t dst, unsigned button, uint8_t v) {
    nbt::most::Msg m;
    m.txType = 0; m.varTag = 1; m.varVal = 0;      // as nbt_hwvideo sends
    m.dst = dst; m.src = src; m.fblock = 0x15; m.inst = 0x0C; m.fkt = 0xC02; m.opType = 0xC; m.hdrTag = 0xFFFFu;
    m.data.assign(8, 0);
    m.data[button - 1] = v;
    return m;
}

unsigned g_auxButton = 7, g_aaButton = 8;
static long long g_favNextCheck = 0;
const char* const kFavDone = RAM3_FAV_DONE;                          // the first session of this boot
// "Connect automatically" unticked: the session starts only after the driver opened our page
const char* const kFavOff = "/var/opt/hmi/data/rw/NbtAndroidAutoRT/gate-on";
// each session native_service starts is taken once, see README.md, Phone session start
const char* const kSessionDone = RAM3_SESSION_DONE;
const char* const kOpenOnConnect = "/var/opt/hmi/data/rw/NbtAndroidAutoRT/open-on-connect";
const char* const kResumeOff = "/var/opt/hmi/data/rw/NbtAndroidAutoRT/resume-off";

void pressFavourite(nbt::most::Client& most, uint16_t src, uint16_t dst, unsigned button) {
    most.send(favMsg(src, dst, button, 2));
    usleep(110000);
    most.send(favMsg(src, dst, button, 1));
    usleep(60000);
    most.send(favMsg(src, dst, button, 0));
}

// "Open when connected": 0 never, 1 at startup (the default), 2 always
static int openMode() {
    char b[16] = {0};
    if (FILE* f = fopen(kOpenOnConnect, "r")) {
        if (!fgets(b, sizeof(b), f)) b[0] = 0;
        fclose(f);
    }
    if (!strncmp(b, "never", 5)) return 0;
    if (!strncmp(b, "always", 6)) return 2;
    return 1;
}

// kSessionDone holds this session: it was taken already
static bool sessionTaken(unsigned session) {
    char d[16] = {0};
    if (FILE* df = fopen(kSessionDone, "r")) {
        if (!fgets(d, sizeof(d), df)) d[0] = 0;
        fclose(df);
    }
    if (d[0] && (unsigned)strtoul(d, 0, 10) == session) return true;
    return false;
}

// decoder mode: the show waits until the head unit has run for decoder.showdelay seconds (default 40), see
// README.md, Hold state: BACK, MENU and the hard keys
static bool decoderWaits() {
    if (access(RAM3_DECODER_MODE, F_OK) == 0) {
        static long long minUp = -1;
        if (minUp < 0) {
            minUp = 40;
            if (FILE* d = fopen("/var/opt/hmi/data/rw/NbtAndroidAutoRT/decoder.showdelay", "r")) {
                long v;
                if (fscanf(d, "%ld", &v) == 1 && v >= 0 && v <= 300) minUp = v;
                fclose(d);
            }
        }
        struct timespec up;
        clock_gettime(CLOCK_MONOTONIC, &up);
        if (up.tv_sec < minUp) {
            static bool told = false;
            if (!told) {
                told = true;
                printf("[Knob] session start: decoder mode, waiting until %lld s after boot (now %ld s)\n", minUp,
                       (long)up.tv_sec);
            }
            return true;   // checked again in 200 ms
        }
    }
    return false;
}

// the session starts: favourite, Resume playback, the show request
static void sessionStarts(nbt::most::Client& most, unsigned session, uint16_t src, uint16_t dst) {
    if (FILE* df = fopen(kSessionDone, "w")) { fprintf(df, "%u\n", session); fclose(df); }
    const bool firstThisBoot = access(kFavDone, F_OK) != 0;
    if (FILE* m = fopen(kFavDone, "w")) fclose(m);
    const int mode = openMode();
    printf("[Knob] session %u starts (%s of this boot), Open when connected: %s\n", session,
           firstThisBoot ? "the first" : "not the first", mode == 0 ? "never" : mode == 2 ? "always" : "at startup");
    if (g_auxButton) {
        printf("[Knob] session running: favourite %u (AUX) %04X->%04X\n", g_auxButton, src, dst);
        pressFavourite(most, src, dst, g_auxButton);
        if (g_aaButton) usleep(1500000);                          // let iDrive switch the source first
    }
    if (access(kResumeOff, F_OK) == 0) printf("[Knob] session start: Resume playback unticked\n");
    else if (access(RAM3_CALL, F_OK) == 0 || access(kPhoneCall, F_OK) == 0)
        printf("[Knob] session start: a call is up, no Resume playback\n");
    else if (FILE* l = fopen(kListen, "w")) {   // listenIfNeeded: our source, then play
        fclose(l);
        printf("[Knob] session start: Resume playback (our source, then play)\n");
    }
    if (access(kFavOff, F_OK) == 0) {
        printf("[Knob] session start: manual connection, our page is open already\n"); return;
    }
    if (g_aaButton && (mode == 2 || (mode == 1 && firstThisBoot))) {
        if (FILE* s = fopen(RAM3_SHOW, "w")) fclose(s);   // the HMI plugin shows the picture (see the header)
        printf("[Knob] session start: Android Auto to the front (show request)\n");
    }
}

// main thread, every 200 ms: a session that starts (see kSessionDone)
void favouritesIfNeeded(nbt::most::Client& most) {
    const long long now = clock_ms();
    if (now < g_favNextCheck) return;
    g_favNextCheck = now + 200;                     // native_service writes "running" as soon as a session starts
    char buf[160];
    FILE* f = fopen(RAM3_STATE, "r");
    if (!f) return;
    const size_t n = fread(buf, 1, sizeof(buf) - 1, f);
    fclose(f);
    buf[n] = 0;
    if (!strstr(buf, "state=running")) return;
    const char* sp = strstr(buf, "session=");
    const unsigned session = sp ? (unsigned)strtoul(sp + 8, 0, 10) : 0;
    if (sessionTaken(session)) return;   // this session was taken already
    pthread_mutex_lock(&g_backMx);
    const uint16_t dst = g_hmiDev, src = g_hmiSrc;
    pthread_mutex_unlock(&g_backMx);
    if (g_auxButton && (!dst || !src)) return;                    // HMI address not known yet (favourite only)
    if (decoderWaits()) return;
    sessionStarts(most, session, src, dst);
}
}  // namespace knob
