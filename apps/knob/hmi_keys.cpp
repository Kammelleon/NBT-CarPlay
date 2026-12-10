// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0

// nbt_knob: hard keys for iDrive: BACK and MENU held, the car icon, our own key messages

#include "apps/knob/knob.hpp"
#include "apps/knob/controller.hpp"
#include "apps/knob/favourites.hpp"
#include "apps/knob/fifo.hpp"
#include "apps/knob/hmi_keys.hpp"
#include "core/base/clock.h"
#define printf stamped

namespace knob {
// a hard key asked for by the HMI plugin (sendHmiKey below); addresses and first message: see README.md, Hold
// state: BACK, MENU and the hard keys

// a long BACK on the TerminalUI hold state, see README.md, Hold state: BACK, MENU and the hard keys
static uint8_t g_rekeyBit = 0;          // under g_backMx: the hard key's sensor bit (MENU 01, BACK 02)
static const char* g_rekeyName = "";
static long long g_rekeyAt = 0;
static bool g_rekeyReady = false;       // under g_backMx: the plugin answered (normal view), the key can go
// MENU for iDrive goes out after the driver's MENU is released, or 3 s after the press (see README.md, Hold state:
// BACK, MENU and the hard keys)
bool g_menuHeld = false;         // under g_backMx
unsigned g_backLongMs = 700;
bool g_backHeld = false;         // under g_backMx: the driver's BACK is down on the Android Auto page, not sent yet
bool g_backLong = false;         // ... and held long enough: it is iDrive's
long long g_backDownMs = 0;
// "Hold BACK to show" (unticked: hold-back-off in the package): BACK held NBT_BACK_LONG_MS with the picture hidden
// shows it; iDrive acts on BACK at the release, so the long press is seen first
bool g_backOutHeld = false;      // under g_backMx: BACK down with the picture not on screen
long long g_backOutDownMs = 0;

void leaveForIdrive(uint8_t bit, const char* name) {   // with g_backMx held
    g_rekeyBit = bit; g_rekeyName = name; g_rekeyAt = clock_ms();
    int fd = open(RAM3_LEAVE, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd >= 0) close(fd);
    fd = open(RAM3_HIDDEN, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd >= 0) close(fd);
    fd = open(RAM3_TUIKEY, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd >= 0) close(fd);
}

// main thread, every loop: a BACK held long enough becomes iDrive's; on the plugin's answer the key goes to iDrive
void tuiKeysIfNeeded(nbt::most::Client& most) {
    pthread_mutex_lock(&g_backMx);
    if (g_backHeld && !g_backLong && clock_ms() - g_backDownMs >= (long long)g_backLongMs) {
        g_backLong = true;
        leaveForIdrive(0x02, "BACK");
        pthread_mutex_unlock(&g_backMx);
        printf("[Knob] BACK held %u ms: for iDrive, leave Android Auto\n", g_backLongMs);
    } else if (g_backOutHeld && clock_ms() - g_backOutDownMs >= (long long)g_backLongMs) {
        g_backOutHeld = false;
        pthread_mutex_unlock(&g_backMx);
        if (FILE* s = fopen(RAM3_SHOW, "w")) {   // "back": also without a session
            fputs("back", s);
            fclose(s);
        }
        printf("[Knob] BACK held %u ms: Android Auto to the front (show request)\n", g_backLongMs);
    } else pthread_mutex_unlock(&g_backMx);
    if (unlink(RAM3_REKEY) == 0) {
        pthread_mutex_lock(&g_backMx);
        const bool fresh = g_rekeyBit && clock_ms() - g_rekeyAt < 3000;
        if (fresh) g_rekeyReady = true; else g_rekeyBit = 0;
        pthread_mutex_unlock(&g_backMx);
        if (!fresh) printf("[Knob] rekey asked, but no key for iDrive in the last 3 s\n");
    }
    pthread_mutex_lock(&g_backMx);
    if (!g_rekeyReady || (g_rekeyBit == 0x01 && g_menuHeld && clock_ms() - g_rekeyAt < 3000)) {
        pthread_mutex_unlock(&g_backMx);
        return;
    }
    const uint8_t bit = g_rekeyBit;
    const char* const name = g_rekeyName;
    g_rekeyReady = false;
    g_rekeyBit = 0;
    pthread_mutex_unlock(&g_backMx);
    sendHmiKey(most, bit, name);
}

// the car's icon (CarPlay's BMW icon, Android Auto's "exit to car") writes /fs/ram3/nbt-aa-oem: MENU, or favourite
// button 8 with "BMW to favourite 8" (bmw-to-fav8)
void oemIfNeeded(nbt::most::Client& most) {
    if (unlink(RAM3_OEM) != 0) return;
    if (access("/var/opt/hmi/data/rw/NbtAndroidAutoRT/bmw-to-fav8", F_OK) == 0) {
        const uint16_t dst = g_hmiDev, src = g_hmiSrc;
        if (!dst || !src) { printf("[Knob] car icon: favourite 8, but the HMI's address is not known yet\n"); return; }
        printf("[Knob] car icon: favourite 8 (%04X->%04X)\n", src, dst);
        pressFavourite(most, src, dst, 8);
        return;
    }
    pthread_mutex_lock(&g_backMx);
    leaveForIdrive(0x02, "BACK");
    pthread_mutex_unlock(&g_backMx);
    printf("[Knob] car icon: MENU (iDrive's menu)\n");
}

// main thread: one hard key press + release to iDrive, as the controller sends it
void sendHmiKey(nbt::most::Client& most, uint8_t bit, const char* what) {
    pthread_mutex_lock(&g_backMx);
    uint16_t src = g_ccsSrc, dst = g_ccsDst;
    const char* from = "last controller key";
    if (!src || !dst) {
        src = g_hmiSrc; dst = g_hmiDev; from = "periodic C06";
        if (!src || !dst) { src = 0x3002; dst = 0x2021; from = "default"; }
    }
    const bool known = g_counterKnown;
    const uint8_t c1 = nextCounter(g_ccsCounter), c2 = nextCounter(c1);
    g_ccsCounter = c2;
    g_ownC20Until = clock_ms() + 1000;
    g_ownKey = bit == 0x01 ? "MENU" : bit == 0x02 ? "BACK" : "?";
    pthread_mutex_unlock(&g_backMx);
    printf("[Knob] %s to iDrive for the HMI plugin (%04X->%04X from the %s, counters %02x %02x%s)\n", what, src, dst,
           from, c1, c2, known ? "" : ", controller silent since boot: ff first");
    if (!known) { most.send(rebaseMsg(src, dst)); usleep(100000); }
    most.send(hardKeyMsg(src, dst, c1, true, bit));
    usleep(100000);
    most.send(hardKeyMsg(src, dst, c2, false, bit));
}
}  // namespace knob
