// SPDX-License-Identifier: GPL-3.0-only
// bounded file I/O and durable replacement on Power-Safe
#ifndef PLATFORM_SMALL_FILE_H
#define PLATFORM_SMALL_FILE_H

#include <fcntl.h>
#include <stdio.h>
#include <unistd.h>

static inline int length(const char *s)
{
    int n = 0;
    while (s[n]) ++n;
    return n;
}

static inline int exists(const char *path) { return access(path, F_OK) == 0; }

static inline int readSmall(const char *path, char *buf, int size)
{
    int fd = open(path, O_RDONLY), n = 0, count = 0;
    if (fd < 0) return -1;
    while (n < size - 1 && (count = read(fd, buf + n, size - 1 - n)) > 0) n += count;
    if (close(fd) != 0 || count < 0) return -1;
    buf[n] = 0;
    return n;
}

static inline int writeSmall(const char *path, const char *data, int durable)
{
    int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    int n = length(data), ok;
    if (fd < 0) return 0;
    ok = write(fd, data, n) == n;
    if (ok && durable) ok = fsync(fd) == 0;
    return close(fd) == 0 && ok;
}

static inline int matches(const char *text, int size, const char *expected)
{
    int i;
    if (size != length(expected)) return 0;
    for (i = 0; i < size; ++i)
        if (text[i] != expected[i]) return 0;
    return 1;
}

/* fsync on the power-safe file system commits a snapshot, so the rename itself survives a reset */
static inline int syncName(const char *path)
{
    int fd = open(path, O_WRONLY), ok;
    if (fd < 0) return 0;
    ok = fsync(fd) == 0;
    return close(fd) == 0 && ok;
}

static inline int writeFile(const char *path, const char *data, int durable)
{
    char tmp[192], actual[64];
    int i, n = length(path);
    if (n + 5 > (int)sizeof(tmp) || (durable && length(data) >= (int)sizeof(actual) - 1)) return 0;
    for (i = 0; i < n; ++i) tmp[i] = path[i];
    tmp[n++] = '.';
    tmp[n++] = 't';
    tmp[n++] = 'm';
    tmp[n++] = 'p';
    tmp[n] = 0;
    if (writeSmall(tmp, data, durable) && rename(tmp, path) == 0) {
        if (!durable) return 1;
        if (syncName(path) && matches(actual, readSmall(path, actual, sizeof(actual)), data)) return 1;
    }
    unlink(tmp);
    return 0;
}

#endif
