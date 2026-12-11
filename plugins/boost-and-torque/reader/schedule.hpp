// SPDX-License-Identifier: GPL-3.0-only
// when the next live and ambient reads are due
#ifndef PLUGINS_BOOST_AND_TORQUE_READER_SCHEDULE_HPP
#define PLUGINS_BOOST_AND_TORQUE_READER_SCHEDULE_HPP

#include "plugins/boost-and-torque/reader/boost_calc.hpp"
#include <limits.h>

namespace boost {

enum { kMinPeriodMs = 100, kMaxWantPeriodMs = 1000, kDefaultPeriodMs = 150,
       kWantAgeMs = 2000, kAmbientMs = 10000 };

inline bool decimal(const char*& p, const char* end, long long& value, long long max) {
    const char* start = p;
    value = 0;
    while (p != end && *p >= '0' && *p <= '9') {
        const int digit = *p++ - '0';
        if (value > (max - digit) / 10) return false;
        value = value * 10 + digit;
    }
    return p != start;
}

inline unsigned wantPeriod(const char* line, size_t n, long long now_ms, unsigned override_ms = 0) {
    if (!line || n < 6 || line[n - 1] != '\n') return 0;
    const char* const end = line + n - 1;
    long long stamp_ms, period_ms;
    if (!decimal(line, end, stamp_ms, LLONG_MAX) || line == end || *line++ != ' ' ||
        !decimal(line, end, period_ms, kMaxWantPeriodMs) || line != end || period_ms < kMinPeriodMs ||
        stamp_ms > now_ms || now_ms - stamp_ms >= kWantAgeMs) return 0;
    return override_ms ? override_ms : (unsigned)period_ms;
}

class Schedule {
public:
    Schedule(long long start_ms, unsigned period_ms)
        : live_ms_(start_ms + kMinPeriodMs), ambient_ms_(start_ms), returned_ms_(-1),
          period_ms_(period_ms), skipped_(0), live_started_(false) {}

    void setPeriod(unsigned period_ms) {
        if (live_started_) live_ms_ += (long long)period_ms - period_ms_;
        period_ms_ = period_ms;
    }

    unsigned period() const { return period_ms_; }

    unsigned take(long long now_ms, bool ready) {
        skipExpired(now_ms);
        if (!ready || (returned_ms_ >= 0 && now_ms < returned_ms_ + period_ms_)) return 0;
        if (now_ms >= ambient_ms_) return kAmbient;
        return now_ms >= live_ms_ ? kLive : 0;
    }

    void returned(unsigned did, long long returned_ms) {
        skipExpired(returned_ms);
        returned_ms_ = returned_ms;
        if (did == kAmbient) ambient_ms_ = returned_ms + kAmbientMs;
        if (did == kLive) {
            live_ms_ += period_ms_;
            live_started_ = true;
        }
    }

    unsigned long long skipped() const { return skipped_; }

private:
    void skipExpired(long long now_ms) {
        if (now_ms >= live_ms_ + period_ms_) {
            const long long missed = (now_ms - live_ms_) / period_ms_;
            live_ms_ += missed * period_ms_;
            skipped_ += missed;
            live_started_ = true;
        }
    }

    long long live_ms_, ambient_ms_, returned_ms_;
    unsigned period_ms_;
    unsigned long long skipped_;
    bool live_started_;
};

}

#endif
