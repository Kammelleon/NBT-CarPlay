// SPDX-License-Identifier: GPL-3.0-only
// match engine replies to the one outstanding read
#include "plugins/boost-and-torque/reader/flight.hpp"
#include "plugins/boost-and-torque/reader/test_check.hpp"
#include <stdlib.h>

namespace {
using namespace boost;
using reader_test::check;

std::vector<uint8_t> bytes(const char* hex) {
    std::vector<uint8_t> out;
    unsigned byte;
    for (; *hex; hex += 2) {
        if (sscanf(hex, "%2x", &byte) != 1) abort();
        out.push_back((uint8_t)byte);
    }
    return out;
}

void receive(Flight& flight, const char* hex, long long now_ms, unsigned sender = 0x120, unsigned op = 0xC) {
    const std::vector<uint8_t> frame = bytes(hex);
    flight.receive(op, sender, frame.data(), frame.size(), now_ms);
}

void testMatching() {
    check(request(kEngine, kLive) == bytes("63F031010F0B120003224205"), "read-only request");
    Flight flight;
    check(flight.begin(0x120, kEngine, kLive, 100), "start a read");
    check(!flight.begin(0x120, kEngine, kAmbient, 101), "only one outstanding read");
    receive(flight, "F06371010F0B1300056242053200", 112);
    check(flight.poll(112).status == kWaiting, "wrong ECU echo");
    receive(flight, "F06371010F0B1200056242016400", 113);
    check(flight.poll(113).status == kWaiting, "wrong DID");
    receive(flight, "F06371010F0C1200056242053200", 114);
    check(flight.poll(114).status == kWaiting, "wrong routine");
    receive(flight, "F06371010F0B1200056242", 115);
    check(flight.poll(115).status == kWaiting, "short frame");
    receive(flight, "F06371010F0B120005624205320000", 116);
    check(flight.poll(116).status == kWaiting, "undeclared trailing bytes");
    receive(flight, "F06371010F0B120006624205320000", 117);
    check(flight.poll(117).status == kWaiting, "oversize positive UDS");
    receive(flight, "A5B671010F0B1200056242053200", 135, 0x121, 0x0);
    const Reply reply = flight.poll(136);
    check(reply.status == kValue && reply.ecu == kEngine && reply.raw == 0x3200 &&
          reply.at_ms == 135 && reply.took_ms == 35, "valid live reply with atypical metadata");
    check(reply.sender == 0x121 && reply.target == 0x120, "sender and requested target recorded");
    check(reply.header[0] == 0xA5 && reply.header[1] == 0xB6, "arbitrary header bytes recorded");
    check(reply.op == 0, "arbitrary op recorded");
    check(flight.begin(0x120, kEngine, kAmbient, 200), "read again after a valid answer");
    receive(flight, "F06371010F0B1200056242016400", 240);
    check(flight.poll(240).status == kValue && flight.poll(240).raw == 0x6400, "valid ambient reply");
}

void testDeadlines() {
    Flight timeout;
    timeout.begin(0x120, kEngine, kLive, 0);
    receive(timeout, "F06371010F0B1200037F1078", 1999);
    check(timeout.poll(2000).status == kTimeout, "unrelated pending does not extend deadline");
    check(!timeout.begin(0x120, kEngine, kLive, 2001), "same DID cannot be retried after timeout");
    receive(timeout, "F06371010F0B1200056242053200", 2002);
    check(timeout.poll(2002).status == kTimeout, "late same-DID reply is ignored");

    Flight outer;
    outer.begin(0x120, kEngine, kLive, 100);
    receive(outer, "ABCD7F317800", 2099, 0x121, 0x1);
    check(outer.poll(2100).status == kWaiting, "outer pending extends deadline without an ECU echo");
    receive(outer, "F06371010F0B1200056242053200", 5099);
    check(outer.poll(5100).status == kValue, "answer within outer pending deadline");

    Flight pending;
    pending.begin(0x120, kEngine, kLive, 100);
    receive(pending, "F06371010F0B1200037F2278", 2099);
    check(pending.poll(2100).status == kWaiting, "matching response pending extends deadline");
    receive(pending, "F06371010F0B1200056242053200", 5099);
    check(pending.poll(5100).status == kValue, "answer within extended deadline");

    Flight capped;
    capped.begin(0x120, kEngine, kLive, 100);
    receive(capped, "F06371010F0B1200037F2278", 2000);
    receive(capped, "F06371010F0B1200037F2278", 5099);
    receive(capped, "F06371010F0B1200056242053200", 5100);
    check(capped.poll(5100).status == kTimeout, "five-second deadline is absolute");
}

void testRefusals() {
    Flight negative;
    negative.begin(0x120, kEngine, kLive, 0);
    receive(negative, "F06371010F0B1200037F2231", 10);
    check(negative.poll(10).status == kNegative && negative.poll(10).reason == 0x31, "negative response");
    Flight refused;
    refused.begin(0x120, kEngine, kLive, 0);
    receive(refused, "ABCD7F3122", 10, 0x121, 0x1);
    const Reply reply = refused.poll(10);
    check(reply.status == kHeadUnit && reply.reason == 0x22 && reply.header[1] == 0xCD && reply.op == 0x1,
          "head unit refusal and its metadata");
    Flight implausible;
    implausible.begin(0x120, kEngine, kAmbient, 0);
    receive(implausible, "F06371010F0B1200056242010001", 10);
    check(implausible.poll(10).status == kImplausible, "implausible ambient");
    check(!plausible(kLive, 2559) && plausible(kLive, 2560) && plausible(kLive, 44800) &&
          !plausible(kLive, 44801), "exact live plausibility boundaries");
}

void testReplyIdentity() {
    Flight flight;
    flight.begin(0x120, kEngine, kLive, 100);
    const std::vector<uint8_t> frame = bytes("F06371010F0B1200056242053200");
    flight.receive(0xC, 0x120, frame.data(), frame.size(), 112, 0x0101, 0x1234ABCD);
    const Reply reply = flight.poll(112);
    check(reply.status == kValue && reply.dst == 0x0101 && reply.tag == 0x1234ABCD, "reply keeps destination and tag");
}
}

int main() {
    testMatching();
    testDeadlines();
    testRefusals();
    testReplyIdentity();
    check(millibar(0x3200, 0x6400) == 0, "contract zero boost");
    check(millibar(0x5A00, 0x6400) == 800, "contract 800 mbar boost");
    check(millibar(0x2300, 0x6400) == -300, "signed boost");
    return reader_test::finish();
}
