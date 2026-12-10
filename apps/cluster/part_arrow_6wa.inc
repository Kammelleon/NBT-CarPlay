// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 JayJay3071 and the NBT Android Auto contributors

// part of nbt_cluster.cpp's single translation unit: the flat 2D maneuver arrows of the 6WA cluster

namespace {

// 6WA flat 2D arrows in instances 0x05/0x06 (see README.md, Cluster models)
void turnArrow6wa(double angDeg) {
    std::vector<V> p; p.push_back(V{86, 106});
    if (angDeg == 0) { p.push_back(V{86, 58}); arrowOutline(p, 7, 22, 19, 3); return; }
    V knee = { 86, 74 };
    p.push_back(knee);
    p.push_back(at(knee, angDeg, 18));
    arrowOutline(p, 7, 20, 18, 3);
}
void uTurn6wa(bool left) {
    const int s = left ? -1 : 1;
    std::vector<V> p;
    p.push_back(V{86.0 - s * 16, 106}); p.push_back(V{86.0 - s * 16, 52});
    p.push_back(V{86.0 + s * 16, 52}); p.push_back(V{86.0 + s * 16, 80});
    arrowOutline(p, 6, 18, 15, 3);
}
void roundabout6wa(double exitDeg, const std::string& others = "") {
    V c = { 86, 70 };
    std::vector<Pt> ring;
    for (int i = 0; i <= 16; ++i) { V p = at(c, i * 22.5, 16); ring.push_back(P(p.x, p.y)); }
    polyline(ring, 2);
    std::vector<Pt> stem;
    stem.push_back(P(86 - 5, 106)); stem.push_back(P(86 + 5, 106));
    stem.push_back(P(86 + 5, 86)); stem.push_back(P(86 - 5, 86));
    polyline(stem, 3);
    for (size_t i = 0; i < others.size();) {
        const double d = 180.0 - atof(others.c_str() + i);
        V a = at(c, d, 16), b = at(c, d, 24);
        std::vector<Pt> stub; stub.push_back(P(a.x, a.y)); stub.push_back(P(b.x, b.y)); polyline(stub, 2);
        const size_t e = others.find(',', i);
        if (e == std::string::npos) break;
        i = e + 1;
    }
    std::vector<V> ex; ex.push_back(at(c, exitDeg, 16)); ex.push_back(at(c, exitDeg, 24));
    arrowOutline(ex, 5, 14, 12, 3);
}
void destination6wa() {
    std::vector<Pt> pole;
    pole.push_back(P(72, 106)); pole.push_back(P(76, 106)); pole.push_back(P(76, 42)); pole.push_back(P(72, 42));
    polyline(pole, 3);
    std::vector<Pt> flag;
    flag.push_back(P(76, 42)); flag.push_back(P(114, 54)); flag.push_back(P(76, 68));
    polyline(flag, 3);
}
void drawManeuver6wa(int type, bool hasAngle, long long angle, const std::string& exits = "") {
    switch (type) {
        case 3: case 5: turnArrow6wa(-45); break;
        case 4: case 6: turnArrow6wa(45); break;
        case 7: turnArrow6wa(-90); break;
        case 8: turnArrow6wa(90); break;
        case 9: turnArrow6wa(-135); break;
        case 10: turnArrow6wa(135); break;
        case 11: uTurn6wa(true); break;
        case 12: uTurn6wa(false); break;
        case 13: case 15: case 17: case 19: case 21: case 23: case 25: case 27: turnArrow6wa(-35); break;
        case 14: case 16: case 18: case 20: case 22: case 24: case 26: case 28: turnArrow6wa(35); break;
        case 29: case 30: case 31: case 32: case 33: case 34: case 35: case 43: case 44: case 45: case 46: {
            double exitDeg = hasAngle ? 180.0 - (double)angle : 0.0;
            if (type == 32 || type == 33 || type == 43 || type == 44) exitDeg = hasAngle ? (double)angle - 180.0 : 0.0;
            roundabout6wa(exitDeg, exits);
            break;
        }
        case 39: case 40: case 41: case 42: destination6wa(); break;
        default: turnArrow6wa(0); break;
    }
}

}  // namespace
