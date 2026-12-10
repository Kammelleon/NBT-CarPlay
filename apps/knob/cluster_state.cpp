// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0

// nbt_knob: the instrument cluster's lists: the event queue, the HMI's own lists and file helpers

#include "apps/knob/knob.hpp"
#include "apps/knob/cluster.hpp"
#include "apps/knob/fifo.hpp"
#define printf stamped

namespace knob {
namespace kl {
// the instrument cluster's lists in the HMI's format (kombi_list.hpp), see README.md, Cluster lists: behaviour; main
// thread only (kl::step), the MOST callbacks only queue events (kl::event) and note the HMI's lists (onKombi)
const char* const kFavFirst = "/var/opt/hmi/data/rw/NbtAndroidAutoRT/favourites-first";
const char* const kRt = "/var/opt/hmi/data/rw/NbtAndroidAutoRT/";
const char* const kKindName[] = { "none", "recent calls", "favourites", "incoming call", "dialling", "call",
                                  "call ended", "track", "overlay menu" };

pthread_mutex_t g_mx = PTHREAD_MUTEX_INITIALIZER;
Event g_q[32];
int g_qn = 0;
long long g_hmiMs = 0;      // the HMI's last list or close to the cluster (a notification to us)
uint16_t g_hmiDev = 0;      // ... and the device it came from
bool g_hmiHeard = false;    // any FBlock CA message from the HMI: the subscription works

void event(int ev, int arg) {
    pthread_mutex_lock(&g_mx);
    if (g_qn < 32) { g_q[g_qn].ev = ev; g_q[g_qn].arg = arg; ++g_qn; }
    pthread_mutex_unlock(&g_mx);
}

void onKombi(const nbt::most::View& m, void*) {
    if (m.src < 0x2000 || m.src > 0x20FF) return;   // the head unit's devices only (the HMI)
    pthread_mutex_lock(&g_mx);
    g_hmiHeard = true;
    g_hmiDev = m.src;
    pthread_mutex_unlock(&g_mx);
    if (m.fkt != kombi::kInfo && m.fkt != kombi::kContent) return;
    pthread_mutex_lock(&g_mx);
    g_hmiMs = nowMs();
    g_hmiDev = m.src;
    pthread_mutex_unlock(&g_mx);
}

List g_cur;
uint8_t g_nextId = 0x80;
int g_signal = 0;
long long g_subscribeAt = 0;    // the next notification request (until the HMI answers)
Call g_call;
long long g_callPollMs = 0, g_titlePollMs = 0;
std::string g_title;

bool readText(const char* path, std::string& out) {
    out.clear();
    FILE* f = fopen(path, "r");
    if (!f) return false;
    char b[1024];
    size_t n;
    while ((n = fread(b, 1, sizeof(b), f)) > 0 && out.size() < 16384) out.append(b, n);
    fclose(f);
    return true;
}
std::vector<std::string> split(const std::string& s, char c) {
    std::vector<std::string> v;
    size_t a = 0;
    for (;;) {
        const size_t b = s.find(c, a);
        if (b == std::string::npos) { v.push_back(s.substr(a)); return v; }
        v.push_back(s.substr(a, b - a));
        a = b + 1;
    }
}
void touchFile(const char* path, const char* text) {
    if (FILE* f = fopen(path, "w")) { if (text) fputs(text, f); fclose(f); }
}
std::string rt(const char* name) { return std::string(kRt) + name; }

void send(nbt::most::Client& most, uint16_t fkt, const std::vector<uint8_t>& d, uint32_t tx) {
    nbt::most::Msg m;
    m.txType = tx; m.varTag = 1; m.varVal = 0; m.hdrTag = 0xFFFFu;
    m.dst = 0x0101; m.src = (uint16_t)most.deviceId(); m.fblock = 0xCA; m.inst = 0x00; m.fkt = fkt; m.opType = 0xC;
    m.data = d;
    most.send(m);
}
uint8_t newId() {
    const uint8_t id = g_nextId;
    g_nextId = g_nextId >= 0xFE ? 0x80 : (uint8_t)(g_nextId + 1);
    return id;
}
}  // namespace kl
}  // namespace knob
