// SPDX-License-Identifier: GPL-3.0-only
// small file and text operations for the loader

static char *put(char *d, const char *s)
{
    while (*s) *d++ = *s++;
    *d = 0;
    return d;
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
