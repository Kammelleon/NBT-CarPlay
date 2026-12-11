// SPDX-License-Identifier: GPL-3.0-only
// the one outstanding read and its deadline
#ifndef PLUGINS_BOOST_AND_TORQUE_READER_FLIGHT_HPP
#define PLUGINS_BOOST_AND_TORQUE_READER_FLIGHT_HPP

#include "plugins/boost-and-torque/reader/boost_calc.hpp"

namespace boost {

enum { kAnswerMs = 2000, kPendingMs = 5000 };

class Flight {
public:
    Flight() : active_(false), failed_(false), target_(0), ecu_(0), did_(0), sent_ms_(0), until_ms_(0) {}

    bool begin(unsigned target, unsigned ecu, unsigned did, long long now_ms) {
        if (active_ || failed_) return false;
        target_ = target;
        ecu_ = ecu;
        did_ = did;
        sent_ms_ = now_ms;
        until_ms_ = now_ms + kAnswerMs;
        reply_ = Reply();
        active_ = true;
        return true;
    }

    void receive(unsigned op, unsigned sender, const uint8_t* p, size_t len, long long now_ms,
                 unsigned dst = 0, unsigned tag = 0) {
        if (!active_ || now_ms < sent_ms_ || poll(now_ms).status != kWaiting) return;
        Reply reply = decode(op, sender, target_, p, len, ecu_, did_);
        reply.dst = dst;
        reply.tag = tag;
        if (reply.status == kPending) {
            until_ms_ = sent_ms_ + kPendingMs;
        } else if (reply.status != kWaiting) {
            reply.at_ms = now_ms;
            reply.took_ms = now_ms - sent_ms_;
            finish(reply);
        }
    }

    Reply poll(long long now_ms) {
        if (active_ && deadlineReached(now_ms)) finish(Reply(kTimeout));
        return reply_;
    }

    bool deadlineReached(long long now_ms) const { return now_ms >= until_ms_; }
    bool active() const { return active_; }

private:
    // The tunnel has no transaction ID. An unresolved request ends this flight's lifetime.
    void finish(const Reply& reply) {
        reply_ = reply;
        active_ = false;
        failed_ = reply.status != kValue;
    }

    bool active_, failed_;
    unsigned target_, ecu_, did_;
    long long sent_ms_, until_ms_;
    Reply reply_;
};

}

#endif
