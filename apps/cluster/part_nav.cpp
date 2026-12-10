// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 JayJay3071 and the NBT Android Auto contributors

// part of nbt_cluster.cpp's single translation unit: nav.state, whether a phone session runs, the unit and street texts

namespace {

struct Nav {
    int status, type, unit, type2, speedLimit; long long angle, dist; bool hasAngle; long mtime;
    std::string distText, road, road2, lanes, exits;
};
bool readNav(Nav& n) {
    struct stat st;
    if (stat(kNav, &st) != 0) return false;
    FILE* f = fopen(kNav, "r");
    if (!f) return false;
    n = Nav(); n.status = n.type = n.unit = n.speedLimit = 0; n.type2 = -1; n.angle = 0; n.dist = -1;
    n.hasAngle = false; n.mtime = (long)st.st_mtime;
    char line[300];
    while (fgets(line, sizeof(line), f)) {
        size_t l = strlen(line);
        while (l && (line[l - 1] == '\n' || line[l - 1] == '\r')) line[--l] = 0;
        if (!strncmp(line, "status=", 7)) n.status = atoi(line + 7);
        else if (!strncmp(line, "type=", 5)) n.type = atoi(line + 5);
        else if (!strncmp(line, "angle=", 6)) n.angle = atoll(line + 6);
        else if (!strncmp(line, "has_angle=", 10)) n.hasAngle = atoi(line + 10) != 0;
        else if (!strncmp(line, "dist_m=", 7)) n.dist = atoll(line + 7);
        else if (!strncmp(line, "dist_text=", 10)) n.distText = line + 10;
        else if (!strncmp(line, "unit=", 5)) n.unit = atoi(line + 5);
        else if (!strncmp(line, "road=", 5)) n.road = line + 5;
        else if (!strncmp(line, "type2=", 6)) n.type2 = atoi(line + 6);
        else if (!strncmp(line, "road2=", 6)) n.road2 = line + 6;
        else if (!strncmp(line, "lanes=", 6)) n.lanes = line + 6;
        else if (!strncmp(line, "exits=", 6)) n.exits = line + 6;
    }
    fclose(f);
    return true;
}
bool aaRunning() {
    FILE* f = fopen(kAaState, "r");
    if (!f) return false;
    char buf[160]; size_t n = fread(buf, 1, sizeof(buf) - 1, f); fclose(f); buf[n] = 0;
    return strstr(buf, "state=running") != 0;
}
std::string unitText(int u) {
    switch (u) {
        case 1: return "m"; case 2: case 3: return "km"; case 4: case 5: return "mi"; case 6: return "ft";
        case 7: return "yd"; default: return "";
    }
}
std::string fitStreet(const std::string& isoIn) {  // the field shows about 15 characters and cuts on the left
    std::string iso = isoIn;
    const char* longForms[] = { "stra\xDF" "e", "Stra\xDF" "e", "strasse", "Strasse" };
    for (int i = 0; i < 4; ++i) {                    // "...straße" becomes "...str."
        size_t p = iso.find(longForms[i]);
        if (p != std::string::npos) iso.replace(p, strlen(longForms[i]), i % 2 ? "Str." : "str.");
    }
    if (iso.size() <= 15) return iso;
    if (iso.compare(0, 9, "Richtung ") == 0) iso.erase(0, 9);   // "Richtung Rhönstr." becomes "Rhönstr."
    if (iso.size() <= 15) return iso;
    size_t cut = iso.rfind(' ', 15);                 // whole words only
    if (cut == std::string::npos || cut < 6) cut = 14;
    std::string r = iso.substr(0, cut);
    while (!r.empty() && (r[r.size() - 1] == ' ' || r[r.size() - 1] == '-')) r.erase(r.size() - 1);
    return r;
}

}  // namespace
