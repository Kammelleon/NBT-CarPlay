/* SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0 */
/* the logs the size guard watches: entries, old session logs and native.log */
#include <sys/types.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#include <signal.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>

#include "core/supervisor/journal.h"
#include "core/supervisor/journal_logs.h"
#include "core/supervisor/log_guard.h"

GuardLog g_logs[32];

/* a log starts (again): entry for it, and the parts of an earlier log of this name go */
void guard_add(const char* name, pid_t group)
{
    static int full_said;
    GuardLog* e = 0;
    char part[sizeof(e->name) + 8];
    int i;
    if (strlen(name) >= sizeof(e->name))
        return;
    for (i = 0; i < GUARD_LOGS && !e; ++i)
        if (!strcmp(g_logs[i].name, name))
            e = &g_logs[i];
    for (i = 0; i < GUARD_LOGS && !e; ++i)
        if (!g_logs[i].name[0])
            e = &g_logs[i];
    if (!e) {
        if (!full_said)
            journal_add("log guard: no free entry, %s is not watched", name);
        full_said = 1;
        return;
    }
    memset(e, 0, sizeof(*e));
    snprintf(e->name, sizeof(e->name), "%s", name);
    e->group = group;
    e->kind = nj_session_log(name, &e->session);
    snprintf(part, sizeof(part), "%s.1", name);
    unlink(part);
    snprintf(part, sizeof(part), "%s.head", name);
    unlink(part);
}

/* a new session starts: logs of sessions older than the last two go with their parts, except the newest of each kind
 * and one whose process group still exists (see apps/supervisor/README.md, Log guard) */
void old_logs(unsigned session)
{
    int i, j;
    for (i = 0; i < GUARD_LOGS; ++i) {
        GuardLog* e = &g_logs[i];
        char part[sizeof(e->name) + 8];
        int newest = 1;
        if (!e->name[0] || !e->kind || !e->group || !nj_old_session(e->session, session))
            continue;
        for (j = 0; j < GUARD_LOGS; ++j)
            if (g_logs[j].name[0] && g_logs[j].kind == e->kind && !strncmp(g_logs[j].name, e->name, e->kind) &&
                g_logs[j].session > e->session)
                newest = 0;
        if (newest || kill(-e->group, 0) == 0 || errno != ESRCH)
            continue;
        unlink(e->name);
        snprintf(part, sizeof(part), "%s.1", e->name);
        unlink(part);
        snprintf(part, sizeof(part), "%s.head", e->name);
        unlink(part);
        e->name[0] = 0;
    }
}

/* boot.sh starts the service with its output on native.log without O_APPEND; stdout and stderr are opened again on
 * it with O_APPEND, each only if it is that very file now, because log_guard only cuts an appended file */
void own_log_appends(void)
{
    struct stat f, s;
    int one, two, fd;
    if (stat("native.log", &f) != 0 || !S_ISREG(f.st_mode))
        return;
    one = fstat(1, &s) == 0 && s.st_dev == f.st_dev && s.st_ino == f.st_ino;
    two = fstat(2, &s) == 0 && s.st_dev == f.st_dev && s.st_ino == f.st_ino;
    if (!one && !two)
        return;
    fd = open("native.log", O_WRONLY | O_APPEND);
    if (fd < 0)
        return;
    if ((!one || dup2(fd, 1) == 1) && (!two || dup2(fd, 2) == 2))
        guard_add("native.log", 0);
    if (fd > 2)
        close(fd);
}
