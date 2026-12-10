// nbt_cluster: Android Auto turn-by-turn in the 6WA and 6WB instrument clusters over MOST (see README.md)
// usage: nbt_cluster [--seconds N]; needs LD_LIBRARY_PATH=/opt/sys/lib:/lib:/usr/lib (DSI library)
#include "platform/most-dsi/most/client.hpp"
#include <ctype.h>
#include <math.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include <string>
#include <vector>
#include "core/contract/ram3_package.h"
#include "core/contract/ram3_screen.h"

#include "apps/cluster/part_link.inc"
namespace {

void onMsg(const nbt::most::View& m, nbt::most::MsgClass cls, void*) {
    if (m.fblock == kFb && m.src == kKombi && m.fkt == 0x000 && m.op == 0xC && !g_probeFktDone) {
        // FktIDs answer: packed 12-bit values; 6WB has C01..C0A, 6WA C03..C0A (see README.md, Cluster models)
        const size_t nvals = (m.len * 2) / 3;
        int hasC01 = 0;
        for (size_t k = 1; k + 1 < nvals; k += 2) {
            const size_t b0 = (3 * k) / 2, b1 = (3 * (k + 1)) / 2;
            const unsigned s = (k & 1) ? ((((unsigned)m.data[b0] & 0x0Fu) << 8) | m.data[b0 + 1])
                                       : (((unsigned)m.data[b0] << 4) | (m.data[b0 + 1] >> 4));
            const unsigned e = ((k + 1) & 1) ? ((((unsigned)m.data[b1] & 0x0Fu) << 8) | m.data[b1 + 1])
                                             : (((unsigned)m.data[b1] << 4) | (m.data[b1 + 1] >> 4));
            if (0xC01u >= s && 0xC01u <= e) hasC01 = 1;
        }
        g_probeFktHasC01 = hasC01;
        g_probeFktDone = 1;
    }
    if (m.fblock == kFb && m.src == kKombi && m.fkt == 0xC04 && (m.op == 0xD || m.op == 0xF) && g_probeC04 < 0)
        g_probeC04 = (m.op == 0xD) ? 1 : 0;
    if (g_benchInst && m.fblock == kFb && m.fkt == 0xC05) {
        if (cls == nbt::most::kTxStatus) printf("[bench] transmit status %u\n", (unsigned)m.varVal);
        else if (m.src == kKombi && m.len >= 2 && (unsigned)((m.data[0] << 8) | m.data[1]) == g_benchInst
                 && g_benchOp < 0) {
            g_benchT = nowMs(); g_benchOp = m.op;
        }
    }
    if (g_probe && m.fblock == kFb && m.src == kKombi && (m.fkt >= 0xC00 || m.fkt == 0x300 || m.op != 0xD)) {
        char hex[100] = ""; size_t o = 0;
        for (size_t i = 0; i < m.len && i < 24; ++i) o += snprintf(hex + o, sizeof(hex) - o, "%02X ", m.data[i]);
        printf("[bmp] answer fkt %03X op %X tx %u len %u: %s\n", m.fkt, m.op, m.txType, (unsigned)m.len, hex);
    }
    if (m.fblock != kFb || m.src != kKombi || m.op != 0xD) return;
    const long long t = nowMs();
    bool ours = false;
    pthread_mutex_lock(&g_mx);
    for (unsigned i = 0; i < 128 && !ours; ++i) {
        Pending& p = g_pend[i];
        if (!p.used && p.fkt == m.fkt && t - p.t < 8000
            && (m.len < 2 || (m.data[0] == p.inst0 && m.data[1] == p.inst1))) {
            p.used = true; ours = true;
        }
    }
    pthread_mutex_unlock(&g_mx);
    if (!ours) {
        // the iDrive navigation draws in bursts; only several foreign drawing results within 3 s count, because single
        // stray results made us yield wrongly
        static long long first = 0; static unsigned count = 0;
        const bool drawing = m.fkt == 0x21D || m.fkt == 0x20E || m.fkt == 0xC06 || m.fkt == 0x227 || m.fkt == 0xC09;
        if (t - first > 3000) { first = t; count = 0; }
        if (drawing) ++count;
        static long long lastLog = 0;
        if (t - lastLog > 1000) {
            lastLog = t;
            printf("[cluster] foreign result fkt %03X len %u: %02X %02X %02X %02X (count %u)\n", m.fkt, (unsigned)m.len,
                   m.len > 0 ? m.data[0] : 0, m.len > 1 ? m.data[1] : 0, m.len > 2 ? m.data[2] : 0,
                   m.len > 3 ? m.data[3] : 0, count);
        }
        if (count >= 4) { g_bmwUntil = t + 20000; ++g_bmwResults; }
    }
}
}  // namespace

#include "apps/cluster/part_commands.inc"
#include "apps/cluster/part_arrow.inc"
#include "apps/cluster/part_arrow_6wa.inc"
#include "apps/cluster/part_detect.inc"
#include "apps/cluster/part_lanes_maneuver.inc"
#include "apps/cluster/part_nav.inc"
#include "apps/cluster/part_bitmap.inc"
#include "apps/cluster/part_picture.inc"
#include "apps/cluster/part_road.inc"
#include "apps/cluster/part_bmp_probe.inc"
#include "apps/cluster/part_map_picture.inc"
#include "apps/cluster/part_bench.inc"

int main(int argc, char** argv) {
    long seconds = 0;
    bool demo = false, frames = false, doBench = false, doBench2 = false, doMapDemo = false; unsigned mapInst = 0x21;
    int forceCluster = 0;   // 0 auto, 1 = 6WA, 2 = 6WB
    int bmpVariant = -1; unsigned bmpInst = 0x18; std::string bmpRoad = "A66";
    for (int i = 1; i < argc; ++i) {
        if (!strcmp(argv[i], "--seconds") && i + 1 < argc) seconds = atol(argv[++i]);
        else if (!strcmp(argv[i], "--6wa")) forceCluster = 1;
        else if (!strcmp(argv[i], "--6wb")) forceCluster = 2;
        else if (!strcmp(argv[i], "--frames")) frames = true;   // test frames in the drawing areas 0x1D, 0x21, 0x23
        else if (!strcmp(argv[i], "--bench")) doBench = true;
        else if (!strcmp(argv[i], "--bench2")) doBench2 = true;
        else if (!strcmp(argv[i], "--mapdemo")) doMapDemo = true;   // with --seconds
        else if (!strcmp(argv[i], "--mapinst") && i + 1 < argc)
            mapInst = (unsigned)strtoul(argv[++i], 0, 16);   // area for --mapdemo, in hex
        else if (!strcmp(argv[i], "--demo")) demo = true;   // fixed test data instead of the phone (with --seconds)
        else if (!strcmp(argv[i], "--bmp") && i + 3 < argc) {   // --bmp VARIANT INST(hex) ROAD   e.g. --bmp 1 18 A66
            bmpVariant = atoi(argv[++i]); bmpInst = (unsigned)strtoul(argv[++i], 0, 16); bmpRoad = argv[++i];
        }
        else { fprintf(stderr, "usage: %s [--seconds N] | --bmp VARIANT INST ROAD\n", argv[0]); return 2; }
    }
    setvbuf(stdout, NULL, _IOLBF, 0);
    signal(SIGTERM, onSignal); signal(SIGINT, onSignal); signal(SIGPIPE, SIG_IGN);
    if (!g_most.setTap(&onMsg, NULL) || !g_most.start("NBTPROJ_CLUSTER")) return 3;
    for (int w = 0; w < 50 && g_most.state() != nbt::most::kUp && !g_stop; ++w) usleep(100000);
    if (g_most.state() != nbt::most::kUp) { printf("[cluster] MOST link not up\n"); return 3; }
    printf("[cluster] v2 up, own device 0x%04X\n", g_most.deviceId());
    if (forceCluster == 1) { g_6wa = true; printf("[cluster] forced 6WA\n"); }
    else if (forceCluster == 2) { g_6wa = false; printf("[cluster] forced 6WB\n"); }
    else detectCluster();
    if (doBench) { bench(); fflush(stdout); _exit(0); }
    if (doBench2) { bench2(); fflush(stdout); _exit(0); }
    if (doMapDemo) { mapDemo(seconds ? seconds : 40, mapInst); fflush(stdout); _exit(0); }
    if (frames) {
        // frame around each area with a mark (an X in 0x21, a middle line in 0x23, nothing in 0x1D)
        g_probe = true;
        struct F { unsigned inst, w, h; int mark; } fs[3] = { { 0x21, 221, 158, 1 }, { 0x23, 283, 40, 2 },
                                                              { 0x1D, 145, 44, 0 } };
        visible(kArea, true);
        for (int i = 0; i < 3; ++i) {
            const F& f = fs[i];
            g_inst = f.inst; g_item = 0x80;
            clearInst(f.inst); colour(f.inst, kColour); lineWidth(f.inst, kLine);
            // frame 5 px inside, because lines on the very edge are cut off, and 1 to 3 filled squares in the middle
            const int m = 5;
            std::vector<Pt> r; r.push_back(P(m, m)); r.push_back(P(f.w - 1 - m, m));
            r.push_back(P(f.w - 1 - m, f.h - 1 - m));
            r.push_back(P(m, f.h - 1 - m)); r.push_back(P(m, m));
            polyline(r, 2);
            const int count = f.mark == 1 ? 1 : f.mark == 2 ? 2 : 3, sz = 12;
            for (int q = 0; q < count; ++q) {
                const int cx = (int)f.w / 2 + (q - (count - 1) / 2.0) * (sz + 8), cy = (int)f.h / 2;
                std::vector<Pt> s; s.push_back(P(cx - sz / 2, cy - sz / 2)); s.push_back(P(cx + sz / 2, cy - sz / 2));
                s.push_back(P(cx + sz / 2, cy + sz / 2)); s.push_back(P(cx - sz / 2, cy + sz / 2));
                polyline(s, 3);
            }
            visible(f.inst, true);
        }
        printf("[frames] drawn, holding %ld s\n", seconds ? seconds : 60);
        for (long i = 0; i < (seconds ? seconds : 60) * 10 && !g_stop; ++i) usleep(100000);
        for (int i = 0; i < 3; ++i) { clearInst(fs[i].inst); visible(fs[i].inst, false); }
        visible(kArea, false);
        printf("[frames] done\n"); fflush(stdout); _exit(0);
    }
    if (bmpVariant >= 0) {
        g_probe = true;
        const bool autobahn = bmpRoad.size() > 1 && bmpRoad[0] == 'A';
        bmpProbe(bmpVariant, bmpInst, autobahn, bmpRoad.substr(1), (uint8_t)(0x40 + bmpVariant));
        for (int i = 0; i < 40 && !g_stop; ++i) usleep(100000);
        printf("[bmp] done\n"); fflush(stdout); _exit(0);
    }

    const long long t0 = nowMs();
    bool shown = false, barShown = false;
    unsigned cur6waBuf = k6waDrawB;   // 6WA: next draw goes into the other buffer, then 20E swaps to it
    int drawn = -1000; long long drawnAngle = -999; std::string drawnExits, drawnLanes;
    std::string shownStreet = "\x01", shownDist = "\x01", shownUnit = "\x01", shownShield;
    int lastBar = -1; unsigned lastBmw = 0;
    while (!g_stop && (!seconds || nowMs() - t0 < seconds * 1000LL)) {
        const long long t = nowMs();
        Nav n;
        bool haveNav;
        if (demo) {                                       // keep right onto the motorway, 2 of 4 lanes, counting down
            n = Nav(); haveNav = true; n.mtime = (long)time(0);
            n.status = 1; n.type = 4; n.hasAngle = false; n.angle = 0; n.unit = 1; n.type2 = -1;
            n.dist = 800 - ((t - t0) / 1000 * 25) % 800;
            char d[16]; snprintf(d, sizeof(d), "%lld", n.dist); n.distText = d;
            n.road = ((t - t0) / 20000) % 2 ? "B 40 Fulda" : "A 66 Frankfurt";   // shield changes every 20 s
            n.lanes = "1o,1o,3h,3h"; n.speedLimit = 50;
        } else haveNav = readNav(n);
        // the phone updates the position about every second while it guides
        const bool fresh = haveNav && time(0) - n.mtime < 15;
        const bool bmw = t < g_bmwUntil;
        if (g_bmwResults != lastBmw) {
            if (!bmw || shown) printf("[cluster] iDrive navigation draws: yielding\n");
            lastBmw = g_bmwResults;
        }
        const bool want = !bmw && fresh && (n.status == 1 || n.status == 3) && (demo || aaRunning());
        if (want && !shown) {
            printf("[cluster] show (%s navigation active)\n", g_6wa ? "6WA" : "6WB");
            if (g_6wa) {
                clearInst(k6waDrawA); clearInst(k6waDrawB);
                visible(k6waArea, true); visible(k6waDist, true); visible(k6waUnit, true);
                cur6waBuf = k6waDrawB;
            } else {
                visible(kOther, false); clearInst(kDraw);
                visible(kLanesAlt, false); clearInst(kLanes);
                visible(kArea, true); visible(kDraw, true); visible(kLanes, true);
                visible(kStreet, true); visible(kDist, true); visible(kUnit, true);
            }
            shown = true; drawn = -1000; lastBar = -1; barShown = false; drawnLanes = "\x01";
            shownStreet = shownDist = shownUnit = "\x01"; shownShield.clear();
        }
        if (want && shown) {
            const int big = n.type;                       // the current step, always (bar = its distance)
            const long long ang = n.hasAngle ? n.angle : -999;
            if (g_6wa) {
                if (big != drawn || ang != drawnAngle || n.exits != drawnExits) {
                    const unsigned nextBuf = (cur6waBuf == k6waDrawA) ? k6waDrawB : k6waDrawA;
                    printf("[cluster] 6WA arrow: type %d (%lld m, buf %02X)\n", big, n.dist, nextBuf);
                    g_inst = nextBuf; g_item = 0;
                    clearInst(nextBuf);
                    drawManeuver6wa(big, n.hasAngle, n.angle, n.exits);
                    swapInst(cur6waBuf, nextBuf);
                    clearInst(cur6waBuf);
                    cur6waBuf = nextBuf;
                    g_inst = kDraw;
                    drawn = big; drawnAngle = ang; drawnExits = n.exits;
                }
                std::string dist = n.distText;
                for (size_t i = 0; i < dist.size(); ++i) if (dist[i] == ',') dist[i] = '.';
                if (dist.size() > 4) dist = dist.substr(0, 4);
                std::string unit = unitText(n.unit);
                if (dist != shownDist) { text(k6waDist, dist); shownDist = dist; }
                if (unit != shownUnit) { text(k6waUnit, unit); shownUnit = unit; }
            } else {
                if (big != drawn || ang != drawnAngle || n.lanes != drawnLanes || n.exits != drawnExits) {
                    printf("[cluster] big arrow: type %d (%lld m), next: type %d '%s'\n", big, n.dist, n.type2,
                           n.road2.c_str());
                    clearInst(kDraw); g_item = 0x80;
                    colour(kDraw, kColour); lineWidth(kDraw, kLine);
                    std::vector<Lane> lanes = parseLanes(n.lanes);
                    g_dy = 0;                                 // lanes have their own strip
                    drawManeuver(big, n.hasAngle, n.angle, n.exits);
                    if (n.lanes != drawnLanes) {
                        if (!lanes.empty()) { printf("[cluster] lanes %s\n", n.lanes.c_str()); drawLanes(lanes); }
                        else clearInst(kLanes);
                    }
                    drawn = big; drawnAngle = ang; drawnLanes = n.lanes; drawnExits = n.exits;
                }
                // top line: street and distance of the current step
                std::string street = fitStreet(toIso(n.road));
                std::string dist = n.distText;
                // the big distance font has no comma ("5,4" shows as "5 4"), the point works
                for (size_t i = 0; i < dist.size(); ++i) if (dist[i] == ',') dist[i] = '.';
                if (dist.size() > 5) dist = dist.substr(0, 5);
                std::string unit = unitText(n.unit);
                // road shield (A = blue, B = yellow) in both RoadIcon areas when the step's road carries a number
                std::string sh = roadShield(n.road);
                if (sh.empty()) sh = roadShield(n.road2);
                // speed limit sign goes into the same picture; Android Auto sends none, only the demo has one
                char key[32]; snprintf(key, sizeof(key), "%s|%d", sh.c_str(), n.speedLimit);
                if (key != shownShield) {
                    if (!sh.empty() || n.speedLimit > 0) {
                        std::vector<uint8_t> rle = rle32(topLine(sh, n.speedLimit));
                        printf("[cluster] top-line picture %s (%u bytes)\n", key, (unsigned)rle.size());
                        addBitmap(kIconA, rle); addBitmap(kIconB, rle);
                        visible(kIconA, true); visible(kIconB, true);
                    } else { visible(kIconA, false); visible(kIconB, false); }
                    shownShield = key;
                }
                if (!sh.empty()) street = fitStreet(toIso(withoutShield(n.road, sh)));
                if (street != shownStreet) { text(kStreet, street); shownStreet = street; }
                if (dist != shownDist) { text(kDist, dist); shownDist = dist; }
                if (unit != shownUnit) { text(kUnit, unit); shownUnit = unit; }
                // distance bar only from 1 km on, empty at the maneuver
                if (n.dist >= 0 && n.dist < kNear) {
                    const int v = (int)(n.dist * 255 / kNear);
                    if (lastBar < 0 || abs(v - lastBar) >= 4) { bar(v); lastBar = v; }
                    if (!barShown) { visible(kBar, true); barShown = true; }
                } else if (barShown) { visible(kBar, false); barShown = false; lastBar = -1; }
            }
        }
        if (!want && shown) {
            if (!bmw) {
                printf("[cluster] hide\n");
                if (g_6wa) {
                    visible(k6waDist, false); visible(k6waUnit, false);
                    clearInst(k6waDrawA); clearInst(k6waDrawB);
                    visible(k6waArea, false);
                } else {
                    clearInst(kDraw); text(kStreet, ""); text(kDist, ""); text(kUnit, "");
                    visible(kIconA, false); visible(kIconB, false); clearInst(kLanes); visible(kLanes, false);
                    visible(kBar, false); visible(kArea, false);
                }
            } else printf("[cluster] handing the cluster to the iDrive navigation\n");
            shown = false;
        }
        usleep(250000);
    }
    if (shown && !(nowMs() < g_bmwUntil)) {
        if (g_6wa) {
            visible(k6waDist, false); visible(k6waUnit, false);
            clearInst(k6waDrawA); clearInst(k6waDrawB);
            visible(k6waArea, false);
        } else {
            clearInst(kDraw); text(kStreet, ""); text(kDist, ""); text(kUnit, ""); visible(kIconA, false);
            visible(kIconB, false);
            clearInst(kLanes); visible(kLanes, false); visible(kBar, false); visible(kArea, false);
        }
        usleep(300000);
    }
    printf("[cluster] end\n");
    fflush(stdout);
    _exit(0);
}
