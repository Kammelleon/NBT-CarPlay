/* SPDX-License-Identifier: GPL-3.0-only
 * libnbt_a2i_shim.so: the CarPlay call's sound into the car's own call audio, clock and log */

/* Copyright (C) 2026 Valentin Radu */
#include "plugins/carplay/calls/a2i/shim.h"

long long now_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (long long)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

void lg(const char* fmt, ...)
{
    char b[400];
    int n, fd;
    va_list a;
    n = snprintf(b, sizeof(b), "%lld [%d] ", now_ms(), (int)getpid());
    va_start(a, fmt);
    n += vsnprintf(b + n, sizeof(b) - (size_t)n - 1, fmt, a);
    va_end(a);
    if (n > (int)sizeof(b) - 2)
        n = (int)sizeof(b) - 2;
    b[n++] = '\n';
    fd = open(LOG_FILE, O_WRONLY | O_CREAT | O_APPEND, 0644);
    if (fd >= 0) {
        if (write(fd, b, (size_t)n) < 0) {
        }
        close(fd);
    }
}
