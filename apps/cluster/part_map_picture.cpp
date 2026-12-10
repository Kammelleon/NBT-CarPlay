// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 JayJay3071 and the NBT Android Auto contributors

// part of nbt_cluster.cpp's single translation unit: test pictures for the bitmap measurements

namespace {

// map-like test picture on a transparent background: detail 0 = route line + position mark, 1 = + six roads,
// 2 = + two filled areas; shift moves everything (a new frame)
double segDist(double px, double py, double ax, double ay, double bx, double by) {
    const double dx = bx - ax, dy = by - ay, l2 = dx * dx + dy * dy;
    double t = l2 > 0 ? ((px - ax) * dx + (py - ay) * dy) / l2 : 0; if (t < 0) t = 0; if (t > 1) t = 1;
    const double qx = ax + t * dx - px, qy = ay + t * dy - py;
    return sqrt(qx * qx + qy * qy);
}
std::vector<uint32_t> mapPicture(int w, int h, int detail, int shift) {
    std::vector<uint32_t> px(w * h, kClear);
    const uint32_t road = 0xFFB0B0B0, route = 0xFF2A7FFF, park = 0xFF2E6B3A, water = 0xFF1E4F8F;
    const double s = shift;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            uint32_t c = kClear;
            if (detail >= 2) {
                if ((x - 40 - s) * (x - 40 - s) + (y - 35) * (y - 35) < 28 * 28) c = park;
                if (x > w - 60 + s && y > h - 45) c = water;
            }
            if (detail >= 1) {
                static const double r[6][4] = { { 0, 30, 1, 60 }, { 0, 110, 1, 95 }, { 0.2, 0, 0.3, 1 },
                                                { 0.75, 0, 0.6, 1 }, { 0, 150, 0.9, 0 }, { 0.5, 0, 1, 120 } };
                for (int i = 0; i < 6; ++i) {
                    const double ax = r[i][0] <= 1 ? r[i][0] * w : r[i][0], ay = r[i][1] <= 1 ? r[i][1] * h : r[i][1];
                    const double bx = r[i][2] <= 1 ? r[i][2] * w : r[i][2], by = r[i][3] <= 1 ? r[i][3] * h : r[i][3];
                    if (segDist(x, y, ax + s, ay, bx + s, by) < 1.5) c = road;
                }
            }
            if (segDist(x, y, w * 0.5 + s, h - 1, w * 0.5 + s, h * 0.55) < 3
                || segDist(x, y, w * 0.5 + s, h * 0.55, w * 0.8 + s, h * 0.15) < 3) c = route;
            if (segDist(x, y, w * 0.5 + s, h - 14, w * 0.5 + s, h - 14) < 6) c = kWhite;
            px[y * w + x] = c;
        }
    return px;
}
// coarse vertical bars over the whole picture: a picture with many runs (size test)
std::vector<uint32_t> barsPicture(int w, int h, int period) {
    std::vector<uint32_t> px(w * h, kClear);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) if ((x / period) % 2) px[y * w + x] = (y / 8) % 2 ? kYellow : kBlue;
    return px;
}

}  // namespace
