// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0

// nbt_knob: the trip computer from the cluster, for the overlay

#include "apps/knob/knob.hpp"
#include "apps/knob/fifo.hpp"
#include "apps/knob/session.hpp"
#include "apps/knob/trip.hpp"
#include "core/base/clock.h"
#define printf stamped

namespace knob {
// trip computer from the cluster (FBlock E0/00 at 0101), see README.md, Trip computer from the cluster
const char* const kTripKombi = RAM3_TRIPKOMBI;
static pthread_mutex_t g_tripMx = PTHREAD_MUTEX_INITIALIZER;
static int g_tripStartH = -1, g_tripStartM = -1, g_tripHours = -1, g_tripMin = -1, g_tripKm = -1, g_tripCons = -1,
        g_tripSpeed = -1;
static bool g_tripDirty = false;
bool g_trip = true;
static long long g_tripNextGet = 0;
unsigned be16(const uint8_t* p) { return (unsigned)p[0] << 8 | p[1]; }
static void setTrip(int& v, int x) { if (v != x) { v = x; g_tripDirty = true; } }

void onTripStatus(const nbt::most::View& m, void*) {
    if (m.src != 0x0101 || m.op != 0xC) return;
    pthread_mutex_lock(&g_tripMx);
    if (m.fkt == 0x509 && m.len >= 10) {
        setTrip(g_tripSpeed, (int)be16(m.data + 4));
        setTrip(g_tripCons, (int)be16(m.data + 8));
    } else if (m.fkt == 0x510 && m.len >= 8) {
        setTrip(g_tripStartH, m.data[5] < 24 ? m.data[5] : -1);
        setTrip(g_tripStartM, m.data[6] < 60 ? m.data[6] : -1);
    } else if (m.fkt == 0x511 && m.len >= 7) {
        setTrip(g_tripHours, (int)be16(m.data + 2));
        setTrip(g_tripMin, m.data[4] < 60 ? m.data[4] : -1);
        setTrip(g_tripKm, (int)be16(m.data + 5));
    }
    pthread_mutex_unlock(&g_tripMx);
}

void tripIfNeeded(nbt::most::Client& most) {
    if (!g_trip || most.state() != nbt::most::kUp) return;
    const long long now = clock_ms();
    // poll KOMBI (0x0101) only while CarPlay / Android Auto is on screen, the overlay is on and the HMI plugin is up:
    // MOST Get polling while idle or locked can keep KOMBI and the MOST ring awake
    if (now >= g_tripNextGet && aaActive() && access(RAM3_PANEL_OFF, F_OK) != 0 &&
        access(RAM3_HMI_DOWN, F_OK) != 0) {
        g_tripNextGet = now + 30000;
        static const uint16_t fkts[] = { 0x509, 0x510, 0x511 };
        for (size_t i = 0; i < 3; ++i) {
            nbt::most::Msg q;
            q.txType = 0; q.varTag = 1; q.varVal = 0;
            q.dst = 0x0101; q.src = (uint16_t)most.deviceId(); q.fblock = 0xE0; q.inst = 0x00; q.fkt = fkts[i];
            q.opType = 0x1;
            q.hdrTag = 0xFFFFu;
            most.send(q);
        }
    }
    pthread_mutex_lock(&g_tripMx);
    if (!g_tripDirty) { pthread_mutex_unlock(&g_tripMx); return; }
    g_tripDirty = false;
    char buf[200];
    const int n = snprintf(buf, sizeof(buf), "start=%d:%02d\nhours=%d\nminutes=%d\nkm=%d\ncons=%d\nspeed=%d\n",
                           g_tripStartH, g_tripStartM < 0 ? 0 : g_tripStartM, g_tripHours, g_tripMin, g_tripKm,
                           g_tripCons, g_tripSpeed);
    pthread_mutex_unlock(&g_tripMx);
    const int fd = open(RAM3_TRIPKOMBI ".new", O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) return;
    const bool ok = write(fd, buf, (size_t)n) == n;
    close(fd);
    if (ok) rename(RAM3_TRIPKOMBI ".new", kTripKombi);
}
}  // namespace knob
