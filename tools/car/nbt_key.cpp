// test tool: sends an iDrive controller key to the HMI as if the controller had sent it; see README.md, "nbt_key"
#include "most/client.hpp"
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

namespace {
volatile sig_atomic_t g_stop = 0;
void onSignal(int) { g_stop = 1; }
long long nowMs() { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (long long)t.tv_sec * 1000 + t.tv_nsec / 1000000; }
long long g_t0 = 0;

pthread_mutex_t g_mx = PTHREAD_MUTEX_INITIALIZER;
bool g_seen = false;            // a C20 from the controller was seen
uint16_t g_src = 0, g_dst = 0;  // its addresses
uint8_t g_counter = 0;          // its last counter
bool g_tiltRightDown = false;
volatile bool g_trigger = false;   // tilt right released: send BACK now

void onE5(const nbt::most::View& m, void*) {
    printf("%6lld ms  E5/%02X fkt=%03X op=%X src=%04X dst=%04X len=%u:", nowMs() - g_t0, m.inst, m.fkt, m.op, m.src, m.dst,
           (unsigned)m.len);
    for (size_t i = 0; i < m.len && i < 16; ++i) printf(" %02x", m.data[i]);
    printf("\n");
    if (m.fkt != 0xC20 || m.inst != 0x01 || m.op != 0xC || m.len < 7) return;
    pthread_mutex_lock(&g_mx);
    if (m.data[2] != 0xFF) { g_seen = true; g_src = m.src; g_dst = m.dst; g_counter = m.data[2]; }
    if (m.data[5] == 0x1D && m.data[3] == 1 && m.data[4] == 2) g_tiltRightDown = true;
    else if (m.data[5] == 0x1D && m.data[3] == 0 && g_tiltRightDown) { g_tiltRightDown = false; g_trigger = true; }
    pthread_mutex_unlock(&g_mx);
}

void onFb03(const nbt::most::View& m, void*) {
    printf("%6lld ms  03/%02X fkt=%03X op=%X src=%04X dst=%04X len=%u:", nowMs() - g_t0, m.inst, m.fkt, m.op, m.src, m.dst,
           (unsigned)m.len);
    for (size_t i = 0; i < m.len && i < 16; ++i) printf(" %02x", m.data[i]);
    if (m.fkt == 0xC03 && m.len >= 5) printf("   <- source %02X%s", m.data[3], m.data[3] == 0xBB ? " (AUX)" : "");
    if (m.op == 0xF && m.len >= 1) {
        static const char* const names[] = { "?", "FBlock not available", "instance not available", "function not available",
                                             "op type not available", "invalid length", "parameter wrong/out of range",
                                             "parameter not available" };
        printf("   <- ERROR %02X %s", m.data[0], m.data[0] < 8 ? names[m.data[0]] : "");
        if ((m.data[0] == 6 || m.data[0] == 7) && m.len >= 2) printf(" (parameter %u)", m.data[1]);
    }
    printf("\n");
}

void onE0(const nbt::most::View& m, void*) {
    printf("%6lld ms  E0/%02X fkt=%03X op=%X src=%04X dst=%04X len=%u:", nowMs() - g_t0, m.inst, m.fkt, m.op, m.src, m.dst,
           (unsigned)m.len);
    for (size_t i = 0; i < m.len && i < 24; ++i) printf(" %02x", m.data[i]);
    if (m.op == 0xF && m.len >= 1) printf("   <- ERROR %02X", m.data[0]);
    printf("\n");
}

nbt::most::Msg e0Msg(uint16_t src, uint16_t dst, uint16_t fkt, uint8_t op, const uint8_t* d, size_t n) {
    nbt::most::Msg m;
    m.txType = 0; m.varTag = 1; m.varVal = 0;
    m.dst = dst; m.src = src; m.fblock = 0xE0; m.inst = 0x00; m.fkt = fkt; m.opType = op; m.hdrTag = 0xFFFFu;
    m.data.assign(d, d + n);
    return m;
}

nbt::most::Msg fb03Msg(uint16_t src, uint16_t fkt, uint8_t op, const uint8_t* d, size_t n) {
    nbt::most::Msg m;
    m.txType = 0; m.varTag = 1; m.varVal = 0;
    m.dst = 0x100E; m.src = src; m.fblock = 0x03; m.inst = 0x00; m.fkt = fkt; m.opType = op; m.hdrTag = 0xFFFFu;
    m.data.assign(d, d + n);
    return m;
}

uint8_t nextCounter(uint8_t c) { c = (uint8_t)(c + 1); return c == 0xFF ? 0 : c; }  // 0xFF is ignored by the firmware

nbt::most::Msg backMsg(uint16_t src, uint16_t dst, uint8_t counter, bool down) {
    nbt::most::Msg m;
    m.txType = 0; m.varTag = 1; m.varVal = 0;      // as nbt_hwvideo sends
    m.dst = dst; m.src = src; m.fblock = 0xE5; m.inst = 0x01; m.fkt = 0xC20; m.opType = 0xC; m.hdrTag = 0xFFFFu;
    const uint8_t d[7] = { 0x01, 0x1D, counter, (uint8_t)(down ? 1 : 0), 0x00, 0x00, 0x02 };
    m.data.assign(d, d + 7);
    return m;
}

int usage() {
    printf("usage: nbt_key --watch [seconds] | nbt_key back [seconds] | nbt_key source [seconds] |"
           " nbt_key cm <fkt hex> <op hex> [data hex bytes...] | nbt_key trip [seconds] [address hex]\n"
           "  cm 053 6 00 10 00 bb = build AUX, cm 053 6 00 11 00 b8 = build browser, cm 054 6 00 12 00 b8 = remove it\n");
    return 1;
}
}

int main(int argc, char** argv) {
    setvbuf(stdout, NULL, _IOLBF, 0);
    signal(SIGTERM, onSignal); signal(SIGINT, onSignal); signal(SIGPIPE, SIG_IGN);
    if (argc < 2) return usage();
    const bool cm = !strcmp(argv[1], "cm");
    const bool watch = !strcmp(argv[1], "--watch"), back = !strcmp(argv[1], "back"), source = !strcmp(argv[1], "source");
    const bool trip = !strcmp(argv[1], "trip");
    if (!watch && !back && !source && !cm && !trip) return usage();
    if (cm ? argc < 4 || argc > 4 + 32 : argc > (trip ? 4 : 3)) return usage();
    const int seconds = cm ? 2 : argc >= 3 ? atoi(argv[2]) : (watch ? 15 : source ? 5 : trip ? 30 : 20);
    const uint16_t tripAddr = trip && argc == 4 ? (uint16_t)strtoul(argv[3], 0, 16) : 0x0101;

    static nbt::most::Client most;
    // the controller keys nbt_knob registers, so the E5 messages are delivered to us
    static const uint16_t keys[] = { 0xE510, 0xE503, 0xE505, 0xE512, 0xE514, 0xE501, 0xE502 };
    if (trip) {
        if (!most.addRoute(0xE0, nbt::most::kAny, nbt::most::kAny, nbt::most::kAny, &onE0, NULL)) return 3;
    } else if (source || cm) {
        if (!most.addRoute(0x03, nbt::most::kAny, nbt::most::kAny, nbt::most::kAny, &onFb03, NULL)) return 3;
    } else if (!most.addRoute(0xE5, nbt::most::kAny, nbt::most::kAny, nbt::most::kAny, &onE5, NULL)) return 3;
    for (size_t i = 0; i < sizeof(keys) / sizeof(keys[0]); ++i) most.addDevCtrl(keys[i]);
    g_t0 = nowMs();
    if (!most.start("NBTPROJ_KEY")) { printf("DSI start failed\n"); return 3; }
    for (int w = 0; w < 50 && most.state() != nbt::most::kUp && !g_stop; ++w) usleep(100000);
    if (most.state() != nbt::most::kUp) { printf("MOST link not up\n"); return 3; }
    printf("our device id %04X%s\n", most.deviceId(), back ? "; tilt the controller right now" : "");

    if (source) {
        const uint16_t me = (uint16_t)most.deviceId();
        printf("Get 03/00 C03 -> 100E: %s\n", most.send(fb03Msg(me, 0xC03, 0x1, NULL, 0)) ? "sent" : "FAILED");
        usleep(500000);
        const uint8_t reg[5] = { 0x01, (uint8_t)(me >> 8), (uint8_t)me, 0x0C, 0x03 };
        printf("notification 03/00 001 {01 %04X 0C03} -> 100E: %s\n", me,
               most.send(fb03Msg(me, 0x001, 0x0, reg, 5)) ? "sent" : "FAILED");
    }
    if (trip) {
        const uint16_t me = (uint16_t)most.deviceId();
        static const uint16_t fkts[] = { 0x509, 0x510, 0x511 };
        for (size_t i = 0; i < 3; ++i) {
            printf("Get E0/00 %03X -> %04X: %s\n", fkts[i], tripAddr,
                   most.send(e0Msg(me, tripAddr, fkts[i], 0x1, NULL, 0)) ? "sent" : "FAILED");
            usleep(200000);
        }
        for (size_t i = 0; i < 3; ++i) {
            const uint8_t reg[5] = { 0x01, (uint8_t)(me >> 8), (uint8_t)me, (uint8_t)(fkts[i] >> 8), (uint8_t)fkts[i] };
            printf("notification E0/00 001 {01 %04X %03X} -> %04X: %s\n", me, fkts[i], tripAddr,
                   most.send(e0Msg(me, tripAddr, 0x001, 0x0, reg, 5)) ? "sent" : "FAILED");
            usleep(200000);
        }
    }
    if (cm) {
        const unsigned fkt = (unsigned)strtoul(argv[2], 0, 16) & 0xFFF, op = (unsigned)strtoul(argv[3], 0, 16) & 0xF;
        uint8_t d[32];
        size_t n = 0;
        for (int i = 4; i < argc; ++i) d[n++] = (uint8_t)strtoul(argv[i], 0, 16);
        printf("03/00 fkt=%03X op=%X len=%u -> 100E:", fkt, op, (unsigned)n);
        for (size_t i = 0; i < n; ++i) printf(" %02x", d[i]);
        printf("  %s\n", most.send(fb03Msg((uint16_t)most.deviceId(), (uint16_t)fkt, (uint8_t)op, d, n)) ? "sent" : "FAILED");
    }
    const long long end = nowMs() + seconds * 1000LL;
    while (!g_stop && nowMs() < end) {
        if (back && g_trigger) {
            pthread_mutex_lock(&g_mx);
            g_trigger = false;
            const uint16_t src = g_src, dst = g_dst;
            const uint8_t c1 = nextCounter(g_counter), c2 = nextCounter(c1);
            g_counter = c2;
            pthread_mutex_unlock(&g_mx);
            printf("tilt right released: sending BACK %04X -> %04X, counters %02x %02x\n", src, dst, c1, c2);
            const bool ok1 = most.send(backMsg(src, dst, c1, true));
            usleep(100000);
            const bool ok2 = most.send(backMsg(src, dst, c2, false));
            printf("send %s / %s\n", ok1 ? "ok" : "FAILED", ok2 ? "ok" : "FAILED");
            usleep(1500000);
            break;
        }
        usleep(20000);
    }
    if (back && !g_seen) printf("no controller C20 message seen\n");
    if (trip) {   // the notifications are cleared again ({02, our id, fkt}, as nbt_knob clears its source notification)
        const uint16_t me = (uint16_t)most.deviceId();
        static const uint16_t fkts[] = { 0x509, 0x510, 0x511 };
        for (size_t i = 0; i < 3; ++i) {
            const uint8_t clr[5] = { 0x02, (uint8_t)(me >> 8), (uint8_t)me, (uint8_t)(fkts[i] >> 8), (uint8_t)fkts[i] };
            most.send(e0Msg(me, tripAddr, 0x001, 0x0, clr, 5));
            usleep(100000);
        }
    }
    fflush(stdout);
    _exit(0);   // as the other MOST tools: no DSI teardown races
}
