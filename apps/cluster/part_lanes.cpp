// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 JayJay3071 and the NBT Android Auto contributors

// part of nbt_cluster.cpp's single translation unit: the lane row and the 6WB maneuver drawing

namespace {

struct Lane { int shape; bool take; };
std::vector<Lane> parseLanes(const std::string& s) {      // shape digit, then h for a lane to take: "4h,1o,1o"
    std::vector<Lane> v;
    size_t i = 0;
    while (i < s.size()) {
        size_t e = s.find(',', i); if (e == std::string::npos) e = s.size();
        if (e > i) { Lane l; l.shape = atoi(s.c_str() + i); l.take = s[e - 1] == 'h'; v.push_back(l); }
        i = e + 1;
    }
    return v;
}
// lane row in the flat strip 0x23 (283 x 40) above the cluster's info line, where the iDrive navigation shows lanes:
// a filled arrow is a lane to take, an outline the others (grey was invisible)
void smallArrow(double cx, double angDeg, bool uturnLeft, bool uturnRight, bool take) {
    const double base = 35, knee = 21;
    const int type = take ? 3 : 2;
    std::vector<V> p; p.push_back(V{cx, base});
    if (uturnLeft || uturnRight) {
        const double s = uturnLeft ? -1 : 1;
        p.push_back(V{cx, 14}); p.push_back(V{cx + s * 10, 14}); p.push_back(V{cx + s * 10, 20});
    } else if (angDeg == 0) p.push_back(V{cx, 14});
    else { V k = { cx, knee }; p.push_back(k); p.push_back(at(k, angDeg, 7)); }
    arrowOutline(p, 3, 8, 7, type);
}
void drawLanes(const std::vector<Lane>& lanes) {
    static const double ang[10] = { 0, 0, -45, 45, -90, 90, -135, 135, 0, 0 };
    const double step = 30, x0 = 141 - step * (lanes.size() - 1) / 2.0;
    g_inst = kLanes; g_item = 0x80;
    clearInst(kLanes); colour(kLanes, kColour); lineWidth(kLanes, kLaneLine);
    for (size_t i = 0; i < lanes.size() && i < 9; ++i) {
        int sh = lanes[i].shape; if (sh < 0 || sh > 9) sh = 1;
        smallArrow(x0 + i * step, ang[sh], sh == 8, sh == 9, lanes[i].take);
    }
    g_inst = kDraw;}
void drawManeuver(int type, bool hasAngle, long long angle, const std::string& exits = "") {
    switch (type) {
        case 3: case 5: turnArrow(-45); break;               // keep / slight left
        case 4: case 6: turnArrow(45); break;                // keep / slight right
        case 7: turnArrow(-90); break;                       // turn left
        case 8: turnArrow(90); break;                        // turn right
        case 9: turnArrow(-135); break;                      // sharp left
        case 10: turnArrow(135); break;                      // sharp right
        case 11: uTurn(true); break;
        case 12: uTurn(false); break;
        case 13: case 15: case 17: case 19: case 21: case 23: case 25: case 27: turnArrow(-35); break;   // ramps left
        case 14: case 16: case 18: case 20: case 22: case 24: case 26: case 28: turnArrow(35); break;    // ramps right
        case 29: case 30: case 31: case 32: case 33: case 34: case 35: case 43: case 44: case 45: case 46: {
            // counter-clockwise (right-hand traffic) roundabouts: exit angle counted counter-clockwise from the entry
            double exitDeg = hasAngle ? 180.0 - (double)angle : 0.0;
            if (type == 32 || type == 33 || type == 43 || type == 44) exitDeg = hasAngle ? (double)angle - 180.0 : 0.0;
            roundabout(exitDeg, exits);
            break;
        }
        case 39: case 40: case 41: case 42: destination(); break;
        default: turnArrow(0); break;                         // straight, depart, name change, unknown
    }
}

}  // namespace
