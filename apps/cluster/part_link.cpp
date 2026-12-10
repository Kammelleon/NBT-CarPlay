// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 JayJay3071 and the NBT Android Auto contributors

// part of nbt_cluster.cpp's single translation unit: the clock, instances, palette, MOST link, send

namespace {

volatile sig_atomic_t g_stop = 0;
void onSignal(int) { g_stop = 1; }
long long nowMs() {
    struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (long long)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

const uint16_t kKombi = 0x0101;
const uint8_t kFb = 0x82;
const unsigned kIconA = 0x18, kIconB = 0x19;         // road icon areas, 305 x 44 (the top line)
const unsigned kLanes = 0x23, kLanesAlt = 0x24;     // flat strip at the bottom, 283 x 40: lane row
const unsigned kArea = 0x17, kStreet = 0x1a, kDist = 0x1b, kUnit = 0x1c, kDraw = 0x1f, kOther = 0x20, kBar = 0x35;
// 6WA instances: arrow double buffer, big distance, small unit, container (see README.md, Cluster models)
const unsigned k6waArea = 0x01, k6waDist = 0x03, k6waUnit = 0x04, k6waDrawA = 0x05, k6waDrawB = 0x06;
bool g_6wa = false;
volatile int g_probeFktDone = 0, g_probeFktHasC01 = 0, g_probeC04 = -1;
const int kNear = 1000;                              // metres: below this the distance bar is shown
const uint8_t kColour = 0x02;                        // palette index: white
const uint8_t kLaneGrey = 0x0e;                      // palette index: grey (lanes not to take)
const uint8_t kLaneLine = 0x03;                      // palette index: lane outlines
const uint8_t kLine = 0x06;                          // line width for command 219
const char* const kNav = RAM3_NAV_STATE;
const char* const kAaState = RAM3_STATE;

nbt::most::Client g_most;

struct Pending { uint16_t fkt; uint8_t inst0, inst1; long long t; bool used; };
Pending g_pend[128];
unsigned g_pendNext = 0;
pthread_mutex_t g_mx = PTHREAD_MUTEX_INITIALIZER;
volatile long long g_bmwUntil = 0;
volatile unsigned g_bmwResults = 0;

bool g_probe = false;                                // --bmp: log every HUDTerminal answer
void put16(std::vector<uint8_t>& b, int v) {
    b.push_back((uint8_t)((v >> 8) & 0xff)); b.push_back((uint8_t)(v & 0xff));
}
void send(uint16_t fkt, const std::vector<uint8_t>& data, uint32_t tx = 4) {
    nbt::most::Msg m;
    // HUDTerminal: transmission type 4, TXControl 0, as the NBT sets it
    m.txType = tx; m.varTag = 1; m.varVal = 0;
    m.dst = kKombi; m.src = 0; m.fblock = kFb; m.inst = 0; m.fkt = fkt; m.opType = 6; m.hdrTag = 0xFFFFu;
    m.data = data;
    pthread_mutex_lock(&g_mx);
    Pending& p = g_pend[g_pendNext++ % 128];
    p.fkt = fkt; p.inst0 = data.size() > 0 ? data[0] : 0; p.inst1 = data.size() > 1 ? data[1] : 0; p.t = nowMs();
    p.used = false;
    pthread_mutex_unlock(&g_mx);
    g_most.send(m);
    usleep(15000);                                   // a few ms between commands, like the NBT's own bursts
}
// results of the cluster reach us on the tap; one that matches none of our commands of the last 8 s means the iDrive
// navigation draws. g_bench*: the answer to the bitmap that --bench sent
volatile unsigned g_benchInst = 0; volatile int g_benchOp = -1; volatile long long g_benchT = 0;

}  // namespace
