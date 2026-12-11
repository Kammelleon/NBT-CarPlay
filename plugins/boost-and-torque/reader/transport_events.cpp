// SPDX-License-Identifier: GPL-3.0-only
// MOST registry, link and frame callbacks of the reader transport
#include "plugins/boost-and-torque/reader/transport.hpp"
#include "plugins/boost-and-torque/reader/files.hpp"

namespace boost {
namespace most = nbt::most;
namespace {

void printFrame(FILE* out, const most::View& m) {
    char data[65];
    const char hex[] = "0123456789ABCDEF";
    const size_t count = m.len < 32 ? m.len : 32;
    for (size_t i = 0; i < count; ++i) {
        data[2 * i] = hex[m.data[i] >> 4];
        data[2 * i + 1] = hex[m.data[i] & 15];
    }
    data[2 * count] = '\0';
    fprintf(out, "frame op=%X src=%04X dst=%04X hdrTag=%08X len=%u data=%s\n",
            (unsigned)m.op, (unsigned)m.src, (unsigned)m.dst, (unsigned)m.hdrTag, (unsigned)m.len, data);
    fflush(out);
}

}

void Transport::registry(uint32_t id, const uint8_t* p, uint32_t len, void* self) {
    if (id != most::kAttrRegistry || len < 4) return;
    const unsigned count = most::rdLe32(p);
    if (count > (len - 4) / 4) return;
    unsigned address = 0;
    bool ambiguous = false;
    for (unsigned i = 0; i < count; ++i) {
        const uint8_t* entry = p + 4 + 4 * i;
        if (most::rdLe16(entry + 2) != kKey) continue;
        const unsigned candidate = most::rdLe16(entry);
        if (!candidate) continue;
        if (address && candidate != address) ambiguous = true;
        address = candidate;
    }
    Transport& t = *static_cast<Transport*>(self);
    Guard guard(t.lock_);
    if (ambiguous || (address && t.target_ && t.target_ != address)) t.lost_ = true;
    else if (address) t.target_ = address;
}

void Transport::link(most::LinkState state, void* self) {
    Transport& t = *static_cast<Transport*>(self);
    Guard guard(t.lock_);
    if (state == most::kUp) t.seen_up_ = true;
    else if (t.seen_up_ || state == most::kRefused) t.lost_ = true;
}

void Transport::receive(const most::View& m, void* self) {
    const long long now_ms = nowMs();
    Transport& t = *static_cast<Transport*>(self);
    most::View trace = most::View();
    uint8_t bytes[32];
    {
        Guard guard(t.lock_);
        if (!t.flight_.active()) return;
        if (t.frame_log_) {
            trace = m;
            const size_t count = m.len < sizeof bytes ? m.len : sizeof bytes;
            for (size_t i = 0; i < count; ++i) bytes[i] = m.data[i];
            trace.data = bytes;
        }
        if (!t.lost_) t.flight_.receive(m.op, m.src, m.data, m.len, now_ms, m.dst, m.hdrTag);
    }
    if (t.frame_log_) printFrame(t.frame_log_, trace);
}

}
