/* SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
 * core/base: the monotonic clock in milliseconds */
#include <time.h>

#include "core/base/clock.h"

long long clock_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (long long)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}
