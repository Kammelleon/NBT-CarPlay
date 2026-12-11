// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Valentin Radu

// The instrument cluster lists (phone, call, station and track skip lists)
// layouts in apps/knob/README.md, Cluster lists

#pragma once
#include <stdint.h>
#include <string>
#include <vector>

namespace kombi {

enum { kMaxChars = 25 };
enum Fkt { kInfo = 0xC01, kContent = 0xC02, kPosition = 0xC03 };

struct Row {
    std::string text;   // UTF-8
    uint8_t ct, tf1, tf2, sym;
};
inline Row textRow(const std::string& t, bool selectable) {
    Row r = { t, 0x02, (uint8_t)(selectable ? 0 : 1), 0x01, 0 };
    return r;
}
inline Row stationRow(const std::string& t) { Row r = { t, 0x01, 0x00, 0x01, 0 }; return r; }
inline Row symbolRow(uint8_t sym, uint8_t tf2) { Row r = { "", 0x03, 0x00, tf2, sym }; return r; }

struct Info {
    uint8_t format, phone;
    uint16_t signal;
    uint8_t e3, e4, e5;
};

inline void put16(std::vector<uint8_t>& v, unsigned x) { v.push_back((uint8_t)(x >> 8)); v.push_back((uint8_t)x); }

// UTF-8 to UTF-16BE, at most kMaxChars characters; outside the BMP or broken: '?'
inline void putText(std::vector<uint8_t>& v, const std::string& s) {
    unsigned n = 0;
    for (size_t i = 0; i < s.size() && n < kMaxChars; ++n) {
        const unsigned char c = (unsigned char)s[i];
        unsigned cp = '?', len = 1;
        if (c < 0x80) cp = c;
        else if ((c & 0xE0) == 0xC0) { len = 2; cp = c & 0x1F; }
        else if ((c & 0xF0) == 0xE0) { len = 3; cp = c & 0x0F; }
        else if ((c & 0xF8) == 0xF0) { len = 4; cp = 0; }
        if (i + len > s.size()) len = (unsigned)(s.size() - i);
        for (unsigned k = 1; k < len; ++k) {
            const unsigned char d = (unsigned char)s[i + k];
            if ((d & 0xC0) != 0x80) { len = k; cp = '?'; break; }
            cp = (cp << 6) | (d & 0x3F);
        }
        if (len == 4 || cp == 0 || cp > 0xFFFF || (cp >= 0xD800 && cp <= 0xDFFF)) cp = '?';
        put16(v, cp);
        i += len;
    }
}

inline std::vector<uint8_t> content(uint8_t id, const std::vector<Row>& rows) {
    std::vector<uint8_t> v(3, 0);
    for (size_t i = 0; i < rows.size(); ++i) {
        const Row& r = rows[i];
        put16(v, (unsigned)(i + 1));
        v.push_back(id); v.push_back(r.ct); v.push_back(r.tf1); v.push_back(r.tf2);
        v.push_back(0);
        putText(v, r.text);
        put16(v, 0);
        v.push_back(r.sym);
    }
    static const uint8_t end[10] = { 0xFF, 0xFF, 0, 0xFF, 0xFF, 0xFF, 0, 0, 0, 0xFF };
    v.insert(v.end(), end, end + 10);
    v[v.size() - 8] = id;
    return v;
}

inline std::vector<uint8_t> position(uint8_t id, unsigned rows, unsigned active, unsigned focus) {
    std::vector<uint8_t> v(1, id);
    put16(v, rows); put16(v, active); put16(v, focus);
    return v;
}

inline std::vector<uint8_t> info(uint8_t id, const Info& i) {
    std::vector<uint8_t> v;
    v.push_back(id); v.push_back(i.format); v.push_back(i.phone);
    put16(v, i.signal);
    v.insert(v.end(), 6, 0);
    v.push_back(i.e3); v.push_back(i.e4); v.push_back(i.e5);
    return v;
}

// the formats the HMI uses; phone and signal are filled in by the caller
inline Info phoneListInfo() { Info i = { 0x08, 0, 0, 0x03, 0x01, 0x02 }; return i; }
inline Info callInfo(uint8_t variant) { Info i = { 0x09, 0, 0, 0x04, variant, 0x02 }; return i; }   // 03 / 02 / 01
inline Info stationListInfo() { Info i = { 0x01, 0, 0, 0x03, 0x01, 0x03 }; return i; }
inline Info skipListInfo() { Info i = { 0x03, 0, 0, 0x04, 0x04, 0x03 }; return i; }
inline Info closedInfo(uint16_t signal) { Info i = { 0, 0, signal, 0, 0, 0 }; return i; }

}  // namespace kombi
