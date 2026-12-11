// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0

// nbt_knob: iDrive controller and steering wheel to Android Auto / CarPlay keys, and the cluster lists; see README.md

#include "core/knob/knob.hpp"
#include "apps/knob/controller.hpp"
#include "apps/knob/fifo.hpp"
#include "apps/knob/knob_keys.hpp"
#include "core/knob/source.hpp"
#include "apps/knob/trace.hpp"
#include "apps/knob/startup.hpp"
#include "core/base/clock.h"
#define printf stamped

namespace knob {
unsigned wheelKey(const char* name, unsigned dflt) {
    const char* v = getenv(name);
    return v && *v ? (unsigned)strtoul(v, 0, 10) : dflt;
}
}  // namespace knob

using namespace knob;

// --send dst,fblock,inst,fkt,op,tx,varTag,varVal,tag[,hexbytes]: one more message; false: not readable
static bool parseSend(char* arg, std::vector<nbt::most::Msg>& sends) {
    unsigned v[9]; char hex[400] = "";
    int k = sscanf(arg, "%x,%x,%x,%x,%x,%x,%x,%x,%x,%399s", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5],
                   &v[6], &v[7], &v[8], hex);
    if (k < 9) { fprintf(stderr, "bad --send %s\n", arg); return false; }
    nbt::most::Msg m;
    m.dst = (uint16_t)v[0]; m.src = 0; m.fblock = (uint8_t)v[1]; m.inst = (uint8_t)v[2]; m.fkt = (uint16_t)v[3];
    m.opType = (uint8_t)v[4]; m.txType = v[5]; m.varTag = v[6]; m.varVal = v[7]; m.hdrTag = v[8];
    for (size_t j = 0; k == 10 && hex[j] && hex[j + 1]; j += 2) {
        unsigned b; sscanf(hex + j, "%2x", &b); m.data.push_back((uint8_t)b);
    }
    sends.push_back(m);
    return true;
}

// --filter / --notify: comma-separated hex FBlocks, at most max in the list
static void parseHexList(char* s, int* list, int& n, int max) {
    while (*s && n < max) {
        list[n++] = (int)strtoul(s, &s, 16); if (*s == ',') ++s; else break;
    }
}

// the command line; -1: go on, else the exit code
static int parseArgs(int argc, char** argv, long& seconds, bool& trace, std::vector<nbt::most::Msg>& sends) {
    for (int i = 1; i < argc; ++i) {
        if (!strcmp(argv[i], "--probe")) return probe();
        if (!strcmp(argv[i], "--trace")) trace = true;
        else if (!strcmp(argv[i], "--filter") && i + 1 < argc) parseHexList(argv[++i], g_filter, g_filter_n, 8);
        else if (!strcmp(argv[i], "--send") && i + 1 < argc) {
            if (!parseSend(argv[++i], sends)) return 2;
        }
        else if (!strcmp(argv[i], "--notify") && i + 1 < argc) parseHexList(argv[++i], g_notify, g_notify_n, 4);
        else if (!strcmp(argv[i], "--seconds") && i + 1 < argc) seconds = atol(argv[++i]);
        else if (!strcmp(argv[i], "--fifo") && i + 1 < argc) g_fifo = argv[++i];
        else { fprintf(stderr, "usage: %s --probe | [--seconds N] [--fifo " RAM3_ROOT "/...]\n", argv[0]); return 2; }
    }
    return -1;
}

int main(int argc, char** argv) {
    long seconds = 0;
    bool trace = false;
    // --send dst,fblock,inst,fkt,op,tx,varTag,varVal,tag[,hexbytes]   (hex, may be given several times; sent in order
    // 300 ms apart once the MOST link is up). src = our own device id.
    std::vector<nbt::most::Msg> sends;
    const int rc = parseArgs(argc, argv, seconds, trace, sends);
    if (rc >= 0) return rc;
    if (strncmp(g_fifo, RAM3_ROOT "/", 9) || strstr(g_fifo, "..") || seconds < 0) return 2;
    startupProcess(trace);

    static nbt::most::Client most;
    static nbt::car::CcsInput ccs;
    // first every E5 message (see g_e5: the key events' messages; onC20 from it), then CcsInput's decoder
    if (!most.addRoute(0xE5, nbt::most::kAny, nbt::most::kAny, nbt::most::kAny, &onE5, NULL))
        printf("[Knob] no room for the controller message route\n");
    if (!ccs.attach(most, nbt::car::readCcsConfig(), &onKnob, NULL)) return 3;
    startupRoutes(most, trace);
    startupTelephone(most, trace);
    startupBluetooth();
    startupClients(trace);
    if (!startupFiles(most, trace)) return 3;
    if (!most.start("NBTPROJ_KNOB")) return 3;
    printf("nbt_knob: observing the iDrive controller, forwarding to %s%s\n", g_fifo, seconds ? "" : " until SIGTERM");
    struct timespec t0, t;
    clock_gettime(CLOCK_MONOTONIC, &t0);
    long last_report = 0;
    loopSends(most, sends);
    if (trace && g_notify_n && most.state() == nbt::most::kUp) notifyAll(most, true);
    bool subscribed = false;
    int counterAsks = 0;
    long long nextCounterAsk = 0;
    while (!g_stop) {
        usleep(20000);
        if (most.state() != nbt::most::kUp) subscribed = false;
        else if (!g_selfDev) g_selfDev = (uint16_t)most.deviceId();   // our own keys' source (ownKey, g_e5)
        else if (!subscribed) subscribed = sourceNotification(most, true);   // answered with the current source
        if (!trace && most.state() == nbt::most::kUp && counterAsks < 3 && clock_ms() >= nextCounterAsk)
            loopCounterAsk(most, counterAsks, nextCounterAsk);
        if (!trace) loopHmiKey(most);
        loopChecks(most, trace);
        clock_gettime(CLOCK_MONOTONIC, &t);
        long el = (long)(t.tv_sec - t0.tv_sec);
        if (seconds && el >= seconds) break;
        loopReport(most, el, last_report);
    }
    loopShutdown(most, trace, subscribed);
}