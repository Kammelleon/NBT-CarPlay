/* the log guard's look at the logs: a log over the limit is copied and cut */
#include <sys/types.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#include <signal.h>
#include <errno.h>
#include <stdio.h>

#include "apps/supervisor/clock.h"
#include "apps/supervisor/journal.h"
#include "apps/supervisor/log_copy.h"
#include "apps/supervisor/log_guard.h"

/* every log in the runtime directory is written with O_APPEND and cut when over 128 KB (see README.md, Log guard) */
#define GUARD_MAX_BYTES 131072
#define GUARD_COPY_BYTES (4 * GUARD_MAX_BYTES)
#define GUARD_SLOW_MS 50
#define GUARD_SAID 8
#ifndef GUARD_EVERY_MS /* a host test looks without waiting */
#define GUARD_EVERY_MS 5000
#endif

/* a log that was cut and has been written again: 1 when nothing more is done with it in this look */
static int guard_after_cut(GuardLog* e, long long size)
{
    if (e->cut_from && size > 0) {   /* written again since the cut */
        const int gap = guard_gap(e->name);
        if (gap < 0)
            return 1;   /* not readable now: nothing is decided, the next look asks again */
        if (gap) {
            e->off = 1;
            journal_add("log guard: %s (%lld bytes) begins with a gap after a cut at %lld, no longer rotated",
                    e->name, size, e->cut_from);
            return 1;
        }
        e->cut_from = 0;
    }
    return 0;
}

/* copy the log to <name>.head or <name>.1 and cut it to 0 bytes */
static void guard_cut(GuardLog* e, long long size)
{
    char part[sizeof(e->name) + 8];
    struct stat st;
    long long kept, began, took;
    int fd;
    began = clock_ms();
    snprintf(part, sizeof(part), "%s.%s", e->name, e->head ? "1" : "head");
    /* of a log far over the limit: <name>.head gets its beginning, <name>.1 its end */
    kept = guard_copy(e->name, part, e->head && size > GUARD_COPY_BYTES ? size - GUARD_COPY_BYTES : 0,
                      GUARD_COPY_BYTES);
    if (stat(e->name, &st) == 0)
        size = (long long)st.st_size;
    fd = open(e->name, O_WRONLY | O_TRUNC);
    if (fd < 0) {
        e->off = 1;
        journal_add("log guard: %s not cut (errno %d), no longer rotated", e->name, errno);
        return;
    }
    close(fd);
    took = clock_ms() - began;
    if (e->said < GUARD_SAID && (kept < 0 || !e->head || took >= GUARD_SLOW_MS || kept >= GUARD_COPY_BYTES)) {
        ++e->said;
        if (kept < 0)
            journal_add("log guard: %s cut at %lld bytes, its text could not be copied to %s", e->name, size, part);
        else
            journal_add("log guard: %s cut at %lld bytes, %lld kept in %s, %lld ms", e->name, size, kept, part, took);
    }
    if (kept >= 0)
        e->head = 1;
    e->cut_from = size;
}

static void guard_look(GuardLog* e)
{
    struct stat st;
    long long size;
    if (!e->name[0] || e->off || stat(e->name, &st) != 0 || !S_ISREG(st.st_mode))
        return;
    size = (long long)st.st_size;
    if (guard_after_cut(e, size))
        return;
    if (size <= GUARD_MAX_BYTES)
        return;
    if (e->group && kill(-e->group, 0) != 0)
        return; /* its program is gone */
    guard_cut(e, size);
}

void log_guard(void)
{
    static long long last;
    long long now = clock_ms();
    int i;
    if (now - last < GUARD_EVERY_MS)
        return;
    last = now;
    for (i = 0; i < GUARD_LOGS; ++i)
        guard_look(&g_logs[i]);
}
