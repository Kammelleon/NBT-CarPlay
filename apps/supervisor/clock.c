/* the monotonic clock of the supervisor in milliseconds */
#include <time.h>

#include "apps/supervisor/clock.h"

long long clock_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (long long)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}
