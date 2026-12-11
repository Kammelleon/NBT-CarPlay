// SPDX-License-Identifier: GPL-3.0-only
// small file and text operations for the loader

static int length(const char *s)
{
    int n = 0;
    while (s[n]) ++n;
    return n;
}

static char *put(char *d, const char *s)
{
    while (*s) *d++ = *s++;
    *d = 0;
    return d;
}

static int exists(const char *path) { return access(path, F_OK) == 0; }

static int readSmall(const char *path, char *buf, int size)
{
    int fd = open(path, O_RDONLY), n;
    if (fd < 0) return -1;
    n = read(fd, buf, size - 1);
    if (close(fd) != 0 || n < 0) return -1;
    buf[n] = 0;
    return n;
}

static int writeSmall(const char *path, const char *data, int durable)
{
    int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    int n = length(data), ok;
    if (fd < 0) return 0;
    ok = write(fd, data, n) == n;
    if (ok && durable) ok = fsync(fd) == 0;
    return close(fd) == 0 && ok;
}

static int matches(const char *text, int size, const char *expected)
{
    int i;
    if (size != length(expected)) return 0;
    for (i = 0; i < size; ++i)
        if (text[i] != expected[i]) return 0;
    return 1;
}

/* fsync on the power-safe file system commits a snapshot, so the rename itself survives a reset */
static int syncName(const char *path)
{
    int fd = open(path, O_WRONLY), ok;
    if (fd < 0) return 0;
    ok = fsync(fd) == 0;
    return close(fd) == 0 && ok;
}

static int writeFile(const char *path, const char *data, int durable)
{
    char tmp[144], actual[48];
    put(put(tmp, path), ".tmp");
    if (writeSmall(tmp, data, durable) && rename(tmp, path) == 0) {
        if (!durable) return 1;
        if (syncName(path) && matches(actual, readSmall(path, actual, sizeof(actual)), data)) return 1;
    }
    unlink(tmp);
    return 0;
}

static char *decimal(char *out, unsigned long value)
{
    char reversed[3 * sizeof(value)];
    int n = 0;
    do {
        reversed[n++] = '0' + value % 10;
        value /= 10;
    } while (value);
    while (n) *out++ = reversed[--n];
    return out;
}
