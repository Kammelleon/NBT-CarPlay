// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 JayJay3071 and the NBT Android Auto contributors

// part of nbt_cluster.cpp's single translation unit: the 6WB maneuver arrows, drawn in perspective into plane 0x1F

namespace {

const double kPi = 3.14159265358979;
const double kHalf = 10;                             // half shaft width
struct V { double x, y; };
V norm(V a) { double l = sqrt(a.x * a.x + a.y * a.y); V r = { l > 0 ? a.x / l : 0, l > 0 ? a.y / l : 0 }; return r; }
Pt P(double x, double y) { Pt p; p.x = (int)floor(x + 0.5); p.y = (int)floor(y + 0.5); return p; }
// path: centre line from the car to the base of the arrow head, which continues the last segment
void arrowOutline(const std::vector<V>& path, double half = kHalf, double headLen = 28, double headHalf = 25,
                  int type = 2) {
    const size_t n = path.size();
    if (n < 2) return;
    // at a joint the inner side meets in the miter point; a sharp turn bevels the outer side, because the miter
    // shoots far out (a 135 degree turn drew a big triangle)
    std::vector<V> sideA, sideB;                         // A = +normal side, B = -normal side
    for (size_t i = 0; i < n; ++i) {
        V d1 = i > 0 ? norm(V{path[i].x - path[i - 1].x, path[i].y - path[i - 1].y})
                     : norm(V{path[1].x - path[0].x, path[1].y - path[0].y});
        V d2 = i + 1 < n ? norm(V{path[i + 1].x - path[i].x, path[i + 1].y - path[i].y}) : d1;
        V n1 = { -d1.y, d1.x }, n2 = { -d2.y, d2.x };
        const double dot = d1.x * d2.x + d1.y * d2.y, cross = d1.x * d2.y - d1.y * d2.x;
        V m = norm(V{n1.x + n2.x, n1.y + n2.y});
        double c = m.x * n1.x + m.y * n1.y; if (c < 0.2) c = 0.2;
        const double k = half / c;
        V mA = { path[i].x + m.x * k, path[i].y + m.y * k }, mB = { path[i].x - m.x * k, path[i].y - m.y * k };
        if (i == 0 || i + 1 == n || dot > 0.5) { sideA.push_back(mA); sideB.push_back(mB); continue; }
        // sharp joint: cross > 0 bends towards +normal, so side B is the outer one
        V a1 = { path[i].x + n1.x * half, path[i].y + n1.y * half },
          a2 = { path[i].x + n2.x * half, path[i].y + n2.y * half };
        V b1 = { path[i].x - n1.x * half, path[i].y - n1.y * half },
          b2 = { path[i].x - n2.x * half, path[i].y - n2.y * half };
        if (cross > 0) { sideA.push_back(mA); sideB.push_back(b1); sideB.push_back(b2); }     // B is outer
        else { sideA.push_back(a1); sideA.push_back(a2); sideB.push_back(mB); }                // A is outer
    }
    V d = norm(V{path[n - 1].x - path[n - 2].x, path[n - 1].y - path[n - 2].y}), nn = { -d.y, d.x };
    V tip = { path[n - 1].x + d.x * headLen, path[n - 1].y + d.y * headLen };
    std::vector<Pt> o;
    for (size_t i = 0; i < sideA.size(); ++i) o.push_back(P(sideA[i].x, sideA[i].y));
    o.push_back(P(path[n - 1].x + nn.x * headHalf, path[n - 1].y + nn.y * headHalf));
    o.push_back(P(tip.x, tip.y));
    o.push_back(P(path[n - 1].x - nn.x * headHalf, path[n - 1].y - nn.y * headHalf));
    for (size_t i = sideB.size(); i-- > 0;) o.push_back(P(sideB[i].x, sideB[i].y));
    if (type == 2) o.push_back(o[0]);                    // closed outline (filled polygons close themselves)
    polyline(o, type);
}
V at(V o, double angDeg, double len) {
    double a = angDeg * kPi / 180; V p = { o.x + sin(a) * len, o.y - cos(a) * len }; return p;
}
double g_dy = 0;                                     // big arrow moved up while a lane row is shown
const double kLift = 32;                             // everything raised
double Y(double y) { return y - g_dy - kLift; }
// the plane is drawn in perspective: vertical distances look about half as long as horizontal ones, so vertical
// components are stretched
const double kStretch = 1.5;
V atS(V o, double angDeg, double len) {
    double a = angDeg * kPi / 180; V p = { o.x + sin(a) * len, o.y - cos(a) * len * kStretch }; return p;
}
void turnArrow(double angDeg) {
    std::vector<V> p; p.push_back(V{116, Y(172)});
    if (angDeg == 0) { p.push_back(V{116, Y(78)}); arrowOutline(p); return; }
    V knee = { 116, Y(128) };
    p.push_back(knee);
    p.push_back(atS(knee, angDeg, 46));
    arrowOutline(p);
}
void uTurn(bool left) {
    int s = left ? -1 : 1;
    std::vector<V> p; p.push_back(V{116.0 - s * 22, Y(172)}); p.push_back(V{116.0 - s * 22, Y(96)});
    p.push_back(V{116.0 + s * 22, Y(96)}); p.push_back(V{116.0 + s * 22, Y(132)});
    arrowOutline(p);
}
void roundabout(double exitDeg, const std::string& others = "") {
    V c = { 116, Y(116) };
    std::vector<Pt> ring;
    for (int i = 0; i <= 16; ++i) { V p = atS(c, i * 22.5, 24); ring.push_back(P(p.x, p.y)); }
    polyline(ring, 2);
    std::vector<Pt> inl; inl.push_back(P(116 - kHalf, Y(172))); inl.push_back(P(116 - kHalf, Y(116) + 24 * kStretch));
    polyline(inl, 2);
    std::vector<Pt> inr; inr.push_back(P(116 + kHalf, Y(172))); inr.push_back(P(116 + kHalf, Y(116) + 24 * kStretch));
    polyline(inr, 2);
    // the roundabout's other exits (CarPlay, nav.state exits=): short stubs, so the arrow's exit can be counted
    for (size_t i = 0; i < others.size();) {
        const double d = 180.0 - atof(others.c_str() + i);
        V a = atS(c, d, 24), b = atS(c, d, 34);
        std::vector<Pt> stub; stub.push_back(P(a.x, a.y)); stub.push_back(P(b.x, b.y)); polyline(stub, 2);
        const size_t e = others.find(',', i);
        if (e == std::string::npos) break;
        i = e + 1;
    }
    std::vector<V> ex; ex.push_back(atS(c, exitDeg, 24)); ex.push_back(atS(c, exitDeg, 44));
    arrowOutline(ex);
}void destination() {
    std::vector<Pt> pole; pole.push_back(P(104, Y(172))); pole.push_back(P(104, Y(90))); polyline(pole, 2);
    std::vector<Pt> flag; flag.push_back(P(104, Y(90))); flag.push_back(P(150, Y(102))); flag.push_back(P(104, Y(116)));
    flag.push_back(P(104, Y(90)));
    polyline(flag, 3);
}

}  // namespace
