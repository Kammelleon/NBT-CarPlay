// SPDX-License-Identifier: GPL-3.0-only
// continuous reads while the page wants them, and the failure report
#ifndef PLUGINS_BOOST_AND_TORQUE_READER_CONTINUOUS_HPP
#define PLUGINS_BOOST_AND_TORQUE_READER_CONTINUOUS_HPP

#include "plugins/boost-and-torque/reader/options.hpp"
#include "plugins/boost-and-torque/reader/files.hpp"
#include "plugins/boost-and-torque/reader/transport.hpp"

namespace boost {

inline int reportFailure(unsigned did, const Reply& reply) {
    char what[96], frame[64] = "";
    int code = 5;
    switch (reply.status) {
        case kNegative: snprintf(what, sizeof what, "DME refused (NRC %02X)", reply.reason); break;
        case kHeadUnit: snprintf(what, sizeof what, "head unit refused (NRC %02X)", reply.reason); break;
        case kImplausible: snprintf(what, sizeof what, "implausible pressure (raw %04X)", reply.raw); break;
        case kTimeout: snprintf(what, sizeof what, "diagnostic reply timed out"); break;
        case kSendBlocked:
            snprintf(what, sizeof what, "reply received, but the MOST send did not return");
            code = 3;
            break;
        default: snprintf(what, sizeof what, "MOST link lost or send failed"); code = 3;
    }
    // the frame that ended the run, for failures that came from one
    if (reply.status == kNegative || reply.status == kHeadUnit || reply.status == kImplausible)
        snprintf(frame, sizeof frame, " sender=%04X dst=%04X hdrTag=%08X", reply.sender, reply.dst, reply.tag);
    char line[192];
    if (did) snprintf(line, sizeof line, "nbt_boost: DID %04X: %s%s\n", did, what, frame);
    else snprintf(line, sizeof line, "nbt_boost: %s%s\n", what, frame);
    fputs(line, stderr);
    return code;
}

struct Stats {
    unsigned requests, replies;
    long long min_ms, sum_ms, max_ms;

    Stats() : requests(0), replies(0), min_ms(0), sum_ms(0), max_ms(0) {}

    void accept(const Reply& reply) {
        const long long ms = reply.took_ms;
        if (!replies || ms < min_ms) min_ms = ms;
        if (ms > max_ms) max_ms = ms;
        ++replies;
        sum_ms += ms;
    }

    void print(unsigned long long skipped, unsigned period_ms) const {
        fprintf(stderr,
                "nbt_boost: requests=%u replies=%u min/avg/max_ms=%lld/%lld/%lld skipped_slots=%llu period=%u\n",
                requests, replies, min_ms, replies ? sum_ms / replies : 0, max_ms, skipped, period_ms);
    }
};

// one statistics line every ten seconds, only after a request
class Report {
public:
    explicit Report(long long start_ms) : due_ms_(start_ms + 10000), skips_(0) {}

    void tick(long long now_ms, const Schedule& schedule) {
        if (now_ms < due_ms_) return;
        if (stats.requests) stats.print(schedule.skipped() - skips_, schedule.period());
        skips_ = schedule.skipped();
        stats = Stats();
        due_ms_ += ((now_ms - due_ms_) / 10000 + 1) * 10000;
    }

    Stats stats;

private:
    long long due_ms_;
    unsigned long long skips_;
};

class Want {
public:
    Want() : period_ms(0), refresh_ms(0) {}

    void refresh(long long now_ms, unsigned override_ms, Schedule& schedule) {
        if (now_ms < refresh_ms) return;
        period_ms = readWantPeriod(override_ms);
        refresh_ms = now_ms + kMinPeriodMs;
        if (period_ms) schedule.setPeriod(period_ms);
    }

    void invalidate() {
        period_ms = 0;
        refresh_ms = 0;
    }

    unsigned period_ms;
    long long refresh_ms;
};

inline int continuous(Transport& tunnel, const Options& opts, long long start_ms) {
    const long long end_ms = start_ms + 1000LL * opts.seconds;
    long long wanted_ms = start_ms;
    Report report(start_ms);
    Schedule schedule(start_ms, opts.period_ms ? opts.period_ms : unsigned(kDefaultPeriodMs));
    Want want;
    Samples samples;
    unsigned did = 0;
    bool counted = false;
    while (!stop) {
        const long long now_ms = nowMs();
        if (now_ms < 0) return 6;
        if (tunnel.linkLost()) return reportFailure(did, Reply(kLink));
        if (did) {
            const Exchange x = tunnel.poll(now_ms);
            if (!counted && x.sent_ms >= 0) {
                ++report.stats.requests;
                counted = true;
            }
            if (x.reply.status == kValue) {
                schedule.returned(did, x.returned_ms);
                report.stats.accept(x.reply);
                samples.accept(did, x.reply);
                if (!samples.publish()) return 6;
            } else if (x.reply.status == kNoWant) {
                want.invalidate();
            } else if (x.reply.status != kWaiting) {
                return reportFailure(did, x.reply);
            }
            if (x.reply.status != kWaiting) did = 0;
        }
        const bool finished = opts.seconds && now_ms >= end_ms;
        if (!did && !finished) want.refresh(now_ms, opts.period_ms, schedule);
        if (want.period_ms) wanted_ms = now_ms;
        const unsigned next = !did || counted ? schedule.take(now_ms, !did && !finished && want.period_ms) : 0;
        report.tick(now_ms, schedule);
        if (!did && finished) break;
        if (!did && opts.idle_exit && now_ms - wanted_ms >= 1000LL * opts.idle_exit) break;
        if (next) {
            did = next;
            counted = false;
            tunnel.submit(kEngine, did, want.period_ms, now_ms);
        }
        usleep(!did && !want.period_ms && want.refresh_ms > now_ms ? (want.refresh_ms - now_ms) * 1000 : 5000);
    }
    return 0;
}

}

#endif
