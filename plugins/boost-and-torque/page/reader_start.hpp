// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// when the page starts the boost reader
#ifndef PLUGINS_BOOST_AND_TORQUE_PAGE_READER_START_HPP
#define PLUGINS_BOOST_AND_TORQUE_PAGE_READER_START_HPP

#include <stdint.h>

namespace page_values {
const unsigned first_pause_ms = 5000;
const unsigned last_pause_ms = 80000;

// When to start the boost reader: at once on focus, then with a growing pause for as long as no boost value arrives.
class ReaderStart {
public:
    ReaderStart() : next_ms_(0), pause_ms_(first_pause_ms) {}

    void focus() {
        next_ms_ = 0;
        pause_ms_ = first_pause_ms;
    }

    bool due(bool have_value, uint64_t now_ms) {
        if (have_value) {
            pause_ms_ = first_pause_ms;
            next_ms_ = now_ms + first_pause_ms;
            return false;
        }
        if (now_ms < next_ms_) return false;
        next_ms_ = now_ms + pause_ms_;
        if (pause_ms_ < last_pause_ms) pause_ms_ *= 2;
        return true;
    }

private:
    uint64_t next_ms_;
    unsigned pause_ms_;
};

}
#endif
