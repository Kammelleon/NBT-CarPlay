/* SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0 */
/* the session journal: sessions.log on flash */
#include <sys/types.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#include <stdarg.h>
#include <stdio.h>

#include "core/base/clock.h"
#include "core/supervisor/journal.h"
#include "core/supervisor/journal_line.h"

/* sessions.log on flash: one short line per event, opened, written once and closed for every line; every failure is
 * ignored (see apps/supervisor/README.md, Session journal) */
#ifndef JOURNAL_FILE /* a host test writes somewhere else */
#define JOURNAL_FILE "/var/opt/hmi/data/rw/NbtAndroidAutoRT/sessions.log"
#endif
#define JOURNAL_MAX_BYTES 32768
#define JOURNAL_SLOW_MS 50 /* a line that took this long to write is followed by a line that says so */

void journal_add(const char* format, ...)
{
    static NjLimit limit;
    static int slow_note;
    char text[NJ_LINE], line[NJ_LINE];
    struct stat st;
    va_list ap;
    unsigned not_written = 0;
    long long now = clock_ms(), took;
    size_t n;
    int fd;
    if (!nj_allow(&limit, now, &not_written))
        return;
    va_start(ap, format);
    vsnprintf(text, sizeof(text), format, ap);
    va_end(ap);
    n = nj_line(line, sizeof(line), now, text, not_written);
    if (!n)
        return;
    if (stat(JOURNAL_FILE, &st) == 0 && st.st_size > JOURNAL_MAX_BYTES && rename(JOURNAL_FILE, JOURNAL_FILE ".1") != 0)
        return;   /* over its size and not to be moved away: nothing more is added to it */
    fd = open(JOURNAL_FILE, O_WRONLY | O_CREAT | O_APPEND, 0600);
    if (fd < 0)
        return;
    if (write(fd, line, n) < 0) {
    }
    close(fd);
    took = clock_ms() - now;
    if (took >= JOURNAL_SLOW_MS && !slow_note) {
        slow_note = 1;
        journal_add("journal: the line before this one took %lld ms to write", took);
        slow_note = 0;
    }
}
