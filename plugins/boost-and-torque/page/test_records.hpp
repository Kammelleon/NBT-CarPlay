// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// fake RAM records and a fixed monotonic time for the page's host tests
#ifndef PLUGINS_BOOST_AND_TORQUE_PAGE_TEST_RECORDS_HPP
#define PLUGINS_BOOST_AND_TORQUE_PAGE_TEST_RECORDS_HPP

#include "plugins/boost-and-torque/page/values.hpp"
#include <assert.h>
#include <string.h>

namespace page_test {
using namespace page_values;

const uint64_t now_ms = 50000;
const char boost_sample[] = "1 50000 19584 50000 25600\n";
const char torque_sample[] = "2 50000 387\n";

inline Line line(const char* record) {
    Line result = {{0}, 0};
    result.size = unsigned(strlen(record));
    assert(result.size < sizeof result.bytes);
    memcpy(result.bytes, record, result.size);
    return result;
}

inline Display display(const char* pressure, const char* moment, uint64_t fake_ms = now_ms) {
    return select(line(pressure), line(moment), fake_ms);
}

inline void expect(const Dial& dial, unsigned image, const char* text) {
    assert(dial.image == image);
    assert(strcmp(dial.text, text) == 0);
}

}
#endif
