// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 JayJay3071 and the NBT Android Auto contributors

// part of nbt_cluster.cpp's single translation unit: bitmap timing runs and the moving test map

namespace {

// sends one bitmap and waits for the cluster's answer; returns the time in ms, -1 = no answer
long benchSend(const char* label, unsigned inst, const std::vector<uint32_t>& px, uint32_t tx, long timeoutMs) {
    std::vector<uint8_t> rle = rle32(px);
    std::vector<uint8_t> b; put16(b, inst); put16(b, 0); put16(b, 0);
    g_bmpId = (uint8_t)(g_bmpId % 200 + 1);
    b.push_back(1); b.push_back(1); b.push_back(0); b.push_back(g_bmpId);
    b.insert(b.end(), rle.begin(), rle.end());
    if (b.size() > 60000) { printf("[bench] %s: %u bytes, too big, skipped\n", label, (unsigned)b.size()); return -1; }
    g_benchOp = -1; g_benchInst = inst;
    const long long t0 = nowMs();
    send(0xC05, b, tx);
    while (g_benchOp < 0 && nowMs() - t0 < timeoutMs && !g_stop) usleep(5000);
    const long ms = g_benchOp < 0 ? -1 : (long)(g_benchT - t0);
    if (ms < 0) printf("[bench] %s: inst %02X tx %u, %u bytes -> NO ANSWER in %ld ms\n", label, inst, (unsigned)tx,
                       (unsigned)b.size(), timeoutMs);
    else printf("[bench] %s: inst %02X tx %u, %u bytes -> op %X after %ld ms (%ld bytes/s)\n", label, inst,
                (unsigned)tx,
                (unsigned)b.size(), g_benchOp, ms, ms > 0 ? (long)(b.size() * 1000 / ms) : 0);
    g_benchInst = 0;
    return g_benchOp == 0xD ? ms : -1;
}
void bench() {
    g_probe = true;
    visible(kArea, true); visible(kIconA, true);
    // the area 0x18 (305 x 44) with small to larger pictures on the control channel
    benchSend("top line, shield", kIconA, topLine("A66", 0), 0, 8000);
    benchSend("top line, shield + sign", kIconA, topLine("A66", 50), 0, 8000);
    benchSend("top line, bars 32", kIconA, barsPicture(kIconW, kIconH, 32), 0, 12000);
    benchSend("top line, bars 12", kIconA, barsPicture(kIconW, kIconH, 12), 0, 20000);
    // the same small picture on the asynchronous channel
    benchSend("top line, shield, async", kIconA, topLine("A66", 0), 1, 4000);
    usleep(500000);
    benchSend("top line, shield again", kIconA, topLine("A66", 0), 0, 8000);
    // does a drawing area (221 x 158) take a bitmap at all
    const unsigned areas[2] = { 0x21, 0x1F };
    for (int a = 0; a < 2 && !g_stop; ++a) {
        clearInst(areas[a]); visible(areas[a], true);
        if (benchSend("map area, route only", areas[a], mapPicture(221, 158, 0, 0), 0, 15000) < 0) {
            visible(areas[a], false); continue;
        }
        usleep(1500000);
        benchSend("map area, route + roads", areas[a], mapPicture(221, 158, 1, 0), 0, 25000);
        usleep(1500000);
        // three frames in a row give the frame rate of a moving map
        const long long t0 = nowMs(); int ok = 0;
        for (int i = 1; i <= 3 && !g_stop; ++i)
            if (benchSend("map frame", areas[a], mapPicture(221, 158, 1, i * 6), 0, 25000) >= 0) ++ok;
        const long long dt = nowMs() - t0;
        printf("[bench] area %02X: %d of 3 frames in %lld ms = %.2f frames/s\n", areas[a], ok, dt,
               dt > 0 ? ok * 1000.0 / dt : 0.0);
        usleep(3000000);
        clearInst(areas[a]); visible(areas[a], false);
    }
    visible(kIconA, false); visible(kIconB, false); visible(kArea, false);
    printf("[bench] done\n");
}
// on tx 0, bitmaps above ~6 KB end with ErrorAck 0C (segmentation error); this run sends map-area pictures of
// growing size on the asynchronous channel (tx 1), then three frames
void bench2() {
    g_probe = false;
    const unsigned a = 0x21;
    visible(kArea, true); clearInst(a); visible(a, true);
    benchSend("async, route only", a, mapPicture(221, 158, 0, 0), 1, 8000);
    usleep(800000);
    benchSend("async, route + roads", a, mapPicture(221, 158, 1, 0), 1, 15000);
    usleep(800000);
    benchSend("async, route + roads + areas", a, mapPicture(221, 158, 2, 0), 1, 15000);
    usleep(800000);
    benchSend("async, bars 16", a, barsPicture(221, 158, 16), 1, 20000);
    usleep(800000);
    const long long t0 = nowMs(); int ok = 0;
    for (int i = 1; i <= 3 && !g_stop; ++i)
        if (benchSend("async map frame", a, mapPicture(221, 158, 1, i * 6), 1, 15000) >= 0) ++ok;
    const long long dt = nowMs() - t0;
    printf("[bench] async: %d of 3 frames in %lld ms = %.2f frames/s\n", ok, dt, dt > 0 ? ok * 1000.0 / dt : 0.0);
    usleep(2000000);
    clearInst(a); visible(a, false); visible(kArea, false);
    printf("[bench] done\n");
}
// --mapdemo N: the test map moves in the middle area 0x21 as fast as the cluster takes it (asynchronous channel)
// for N seconds
void mapDemo(long seconds, unsigned a) {
    // exact area sizes (ImageGetSize): a bitmap must match them
    const int w = a == 0x1D || a == 0x1E ? 145 : a == 0x23 || a == 0x24 ? 283 : 221;
    const int h = a == 0x1D || a == 0x1E ? 44 : a == 0x23 || a == 0x24 ? 40 : 158;
    if (a == 0x1F) visible(0x20, false);
    if (a == 0x21) visible(0x22, false);
    visible(kArea, true); clearInst(a); visible(a, true);
    printf("[mapdemo] area %02X %dx%d\n", a, w, h);
    const long long t0 = nowMs(); int frames = 0, shift = 0;
    while (!g_stop && nowMs() - t0 < seconds * 1000LL) {
        if (benchSend("map demo", a, mapPicture(w, h, 2, shift), 1, 5000) >= 0) ++frames;
        shift = (shift + 4) % 60;
    }
    const long long dt = nowMs() - t0;
    printf("[mapdemo] %d frames in %lld ms = %.2f frames/s\n", frames, dt, dt > 0 ? frames * 1000.0 / dt : 0.0);
    clearInst(a); visible(a, false); visible(kArea, false);
}

}  // namespace
