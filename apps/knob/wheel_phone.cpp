// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0

// nbt_knob: the steering wheel's phone button and iDrive's phone list holding the roller

#include "apps/knob/knob.hpp"
#include "apps/knob/call.hpp"
#include "apps/knob/cluster.hpp"
#include "apps/knob/fifo.hpp"
#include "apps/knob/session.hpp"
#include "apps/knob/wheel.hpp"
#define printf stamped

namespace knob {
long long g_listUntil = 0;      // roller for iDrive's phone list until then
unsigned g_listHoldMs = 4000;

static bool g_phoneDown = false;
// the iPhone's call is only over CarPlay: no phone connected to the car's telephone (callSourceIfNeeded keeps it)
volatile bool g_cpOnly = false;
// the cluster's phone list opens on the PHONE release: opened on the press it lost to the HMI's own list
static bool g_phoneListPressed = false;
// the PHONE key's press / release edge; true: the release opened the cluster's phone list
static bool phoneEdge(const nbt::most::View& m, bool listPhone) {
    if (m.fkt == 0x400 && m.len >= 1 && (m.data[0] == 1) != g_phoneDown && m.data[0] <= 1) {
        g_phoneDown = m.data[0] == 1;
        if (!listPhone || !g_phoneDown) wheelKeyLine(79, g_phoneDown ? 1 : 0, "PHONE");
        if (!g_phoneDown && g_phoneListPressed) {
            g_phoneListPressed = false;
            kl::event(kl::kPhone, 0);
            return true;
        }
    }
    return false;
}

// the PHONE key in the CarPlay-only call mode, see README.md, Phone button and the CarPlay-only call mode
static bool phoneTelMode(const nbt::most::View& m, bool listPhone, bool telCall) {
    if (m.fkt == 0x400 && m.len >= 1 && m.data[0] == 1 && telModeOn() && sessionRunning()) {
        static long long last = 0;
        const long long now = nowMs();
        if (now - last < 500) return true;
        last = now;
        if (telCall) {
            if (FILE* f = fopen(RAM3_PHONE_BACK, "w")) { fputs("6\n", f); fclose(f); }
            printf("[Wheel] phone button during the iPhone's call (answer / end over CarPlay)\n");
            return true;
        }
        if (listPhone) {
            g_phoneListPressed = true;   // the list on the release
            if (access(RAM3_HIDDEN, F_OK) != 0)
                if (FILE* f = fopen(RAM3_PHONE_BACK, "w")) { fputs("5\n", f); fclose(f); }
            printf("[Wheel] phone button, no call: the cluster's phone list\n");
            return true;
        }
    }
    return false;
}

// the PHONE press while the call is only over CarPlay, or iDrive's phone list holding the roller
static bool phoneCpOnlyOrList(const nbt::most::View& m, bool telCall) {
    if (m.fkt == 0x400 && m.len >= 1 && m.data[0] == 1 && (g_cpOnly || telCall) &&
        access(RAM3_HIDDEN, F_OK) != 0) {
        if (access(RAM3_PHONE_BACK, F_OK) != 0) {
            if (FILE* f = fopen(RAM3_PHONE_BACK, "w")) { if (telCall) fputs("2\n", f); fclose(f); }
            printf("[Wheel] phone button, call only over CarPlay: back to CarPlay after iDrive's %s\n",
                   telCall ? "Telephone menu" : "Bluetooth page");
        }
        return true;
    }
    if (m.fkt == 0x400 && m.len >= 1 && m.data[0] == 1 && g_listHoldMs) {
        const bool copy = g_listUntil - (nowMs() + g_listHoldMs) > -200;   // the same press, once per HMI receiver
        g_listUntil = nowMs() + g_listHoldMs;
        if (!copy)
            printf("[Wheel] phone button: roller stays with iDrive (phone list) until %u s without a turn\n",
                   g_listHoldMs / 1000);
        return true;
    }
    return false;
}

// phone button: HEADSETHOOK 79 answers / ends a CarPlay call; Android Auto drops it; iDrive still gets the button
// called for every wheel message, the roller's too, as telCallNow() was read before the roller filter
bool wheelPhoneKey(const nbt::most::View& m) {
    const bool listPhone = m.fkt == 0x400 && telModeOn() && !telCallNow() && sessionRunning() && carPlaySession();
    if (phoneEdge(m, listPhone)) return true;
    const bool telCall = telCallNow();
    if (phoneTelMode(m, listPhone, telCall)) return true;
    if (phoneCpOnlyOrList(m, telCall)) return true;
    return false;
}
}  // namespace knob
