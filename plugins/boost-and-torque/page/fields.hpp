// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// one RAM record line and the decimal fields in it
#ifndef PLUGINS_BOOST_AND_TORQUE_PAGE_FIELDS_HPP
#define PLUGINS_BOOST_AND_TORQUE_PAGE_FIELDS_HPP

#include <stdint.h>
#include <limits.h>

namespace page_values {
struct Line {
    char bytes[96];
    unsigned size;
};

class Fields {
public:
    explicit Fields(const Line& line) : next_(line.bytes), end_(line.bytes + line.size) {}

    bool number(uint64_t& value, uint64_t limit = ~uint64_t(0)) {
        if (!digit()) return false;
        value = 0;
        const uint64_t max_value = ~uint64_t(0);
        const uint64_t cutoff = max_value / 10;
        const unsigned last = unsigned(max_value % 10);
        do {
            const unsigned digit_value = unsigned(*next_++ - '0');
            if (value > cutoff || (value == cutoff && digit_value > last)) return false;
            value = value * 10 + digit_value;
        } while (digit());
        return value <= limit;
    }

    bool integer(int& value) {
        const bool negative = take('-');
        if (!negative) take('+');
        uint64_t magnitude;
        if (!number(magnitude, uint64_t(INT_MAX) + negative)) return false;
        value = negative && magnitude ? -int(magnitude - 1) - 1 : int(magnitude);
        return true;
    }

    bool separator() {
        const char* start = next_;
        while (take(' ') || take('\t')) {}
        return next_ != start;
    }

    bool complete() {
        separator();
        take('\r');
        return take('\n') && next_ == end_;
    }

private:
    bool digit() const { return next_ != end_ && *next_ >= '0' && *next_ <= '9'; }
    bool take(char ch) {
        if (next_ == end_ || *next_ != ch) return false;
        ++next_;
        return true;
    }
    const char* next_;
    const char* end_;
};

}
#endif
