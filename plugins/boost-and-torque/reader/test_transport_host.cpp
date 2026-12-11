// SPDX-License-Identifier: GPL-3.0-only
// replay registry updates and blocked sends through the reader transport
#include "plugins/boost-and-torque/reader/continuous.hpp"
#include <assert.h>
#include <atomic>

namespace {
namespace most = nbt::most;
using namespace boost;

most::InfoTapCb registry;
void* receiver;
std::atomic<long long> clock_ns(1000000000);
std::atomic<unsigned> replies(0);
std::atomic<bool> hold_send(true);

void announce(unsigned key, unsigned address, unsigned second = 0) {
    std::vector<uint8_t> data;
    most::putLe32(data, second ? 2 : 1);
    most::putLe16(data, address);
    most::putLe16(data, key);
    if (second) {
        most::putLe16(data, second);
        most::putLe16(data, key);
    }
    registry(most::kAttrRegistry, &data[0], data.size(), receiver);
}

void waitForReplies(unsigned count) {
    for (unsigned i = 0; i < 1000 && replies < count; ++i) usleep(1000);
    assert(replies == count);
}

Exchange waitForValue(Transport& tunnel) {
    for (unsigned i = 0; i < 1000; ++i) {
        const Exchange x = tunnel.poll(nowMs());
        if (x.reply.status != kWaiting) return x;
        usleep(1000);
    }
    assert(false);
    return tunnel.poll(nowMs());
}

void testSends(Transport& tunnel, FILE* trace) {
    tunnel.submit(kEngine, kAmbient, 0, nowMs());
    waitForReplies(1);
    assert(tunnel.poll(nowMs()).reply.status == kWaiting);
    clock_ns = 1080100000;
    hold_send = false;
    const Exchange timely = waitForValue(tunnel);
    assert(timely.reply.status == kValue && timely.reply.raw == 0x6400 && timely.reply.at_ms == 1000);
    assert(timely.sent_ms == 1000 && timely.returned_ms == 1081);
    Schedule fast(1000, 100);
    fast.returned(kAmbient, timely.returned_ms);
    assert(fast.take(1180, true) == 0 && fast.take(1181, true) == kLive);

    char line[160];
    rewind(trace);
    assert(fgets(line, sizeof line, trace));
    assert(strstr(line, "src=0120 dst=5001 hdrTag=1234ABCD len=14"));
    assert(fseek(trace, 0, SEEK_END) == 0);

    clock_ns = 1181000000;
    hold_send = true;
    tunnel.submit(kEngine, kLive, 0, nowMs());
    waitForReplies(2);
    clock_ns = 3180000000;
    assert(tunnel.poll(nowMs()).reply.status == kWaiting);
    clock_ns = 3181000000;
    const Reply blocked = tunnel.poll(nowMs()).reply;
    assert(blocked.status == kSendBlocked && blocked.raw == 0x3200 && blocked.at_ms == 1181 && blocked.took_ms == 0);
    assert(reportFailure(kLive, blocked) == 3);
    hold_send = false;
    tunnel.submit(kEngine, kLive, 0, nowMs());
    assert(tunnel.poll(nowMs()).reply.status == kSendBlocked);
    assert(replies == 2);
}
}

extern "C" int __wrap_clock_gettime(clockid_t, struct timespec* time) {
    const long long ns = clock_ns;
    time->tv_sec = ns / 1000000000;
    time->tv_nsec = ns % 1000000000;
    return 0;
}

namespace boost {
volatile sig_atomic_t stop = 0;
}

namespace nbt {
DsiClient::DsiClient() {}
namespace most {
Client::Client() {}
LinkState Client::state() const { return kUp; }
bool Client::start(const char*) { return true; }
bool Client::setInfoTap(InfoTapCb cb, void* user) { registry = cb; receiver = user; return true; }
bool Client::addRoute(uint8_t block, int inst, int fkt, int op, Handler cb, void* user) {
    return router_.add(block, inst, fkt, op, cb, user);
}
bool Client::addDevCtrl(uint16_t) { return true; }
bool Client::addLinkListener(LinkCb, void*) { return true; }

bool Client::send(const Msg& msg) {
    const uint8_t did = msg.data[11];
    const uint8_t payload[] = {0xF0, 0x63, 0x71, 1, 0x0F, 0x0B, 0x12, 0, 5, 0x62, 0x42,
                               did, uint8_t(did == 1 ? 0x64 : 0x32), 0};
    const View view = {0, 1, 0, 0x5001, 0x120, 6, 0xF0, 0x050, 0xC, 0x1234ABCD, payload, sizeof payload, 0};
    router_.dispatch(view);
    ++replies;
    while (hold_send) usleep(1000);
    return true;
}
}
}

int main() {
    FILE* trace = fopen("out/transport-trace.tmp", "w+");
    assert(trace && unlink("out/transport-trace.tmp") == 0);
    static Transport tunnel(trace, 0);
    assert(tunnel.start());
    announce(0x06F0, 0x120);
    announce(0x07F0, 0x121);
    announce(0x06F0, 0);
    announce(0x06F0, 0, 0x120);
    announce(0x06F0, 0x120, 0x120);
    assert(tunnel.target() == 0x120 && !tunnel.linkLost());
    testSends(tunnel, trace);
    announce(0x06F0, 0x121);
    assert(tunnel.linkLost());
    fclose(trace);

    static Transport ambiguous(NULL, 0);
    assert(ambiguous.start());
    announce(0x06F0, 0x120, 0x121);
    assert(ambiguous.linkLost());
    puts("ALL OK");
    fflush(stdout);
    _exit(0);
}
