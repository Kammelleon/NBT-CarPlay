// SPDX-License-Identifier: GPL-3.0-only
// check counter shared by the reader's host tests
#ifndef PLUGINS_BOOST_AND_TORQUE_READER_TEST_CHECK_HPP
#define PLUGINS_BOOST_AND_TORQUE_READER_TEST_CHECK_HPP

#include <stdio.h>

namespace reader_test {
struct Count {
    unsigned checks, failures;
};

inline Count& count() {
    static Count total = {0, 0};
    return total;
}

inline void check(bool ok, const char* name) {
    ++count().checks;
    if (!ok) {
        ++count().failures;
        printf("FAIL %s\n", name);
    }
}

inline int finish() {
    printf("%u checks, %u failed\n", count().checks, count().failures);
    if (!count().failures) puts("ALL OK");
    return count().failures ? 1 : 0;
}
}
#endif
