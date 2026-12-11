/* SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0 */
/* journal lines for programs and sessions that ended */
#include <sys/types.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <fcntl.h>
#include <unistd.h>
#include <stdio.h>

#include "core/supervisor/child.h"
#include "core/supervisor/ended.h"
#include "core/supervisor/journal.h"
#include "core/supervisor/journal_end.h"
#include "core/supervisor/program_logs.h"

/* the wait status of a child that has ended, once: "exit=N" or "signal=N", then "by=self" (found ended) or
 * "by=service" (child_end() ended it, so signal=15 is our own SIGTERM); 0 when there is none */
static int status_text(Child* c, char* text, size_t size)
{
    char st[24];
    if (c->pid || !c->reaped)
        return 0;
    nj_status(st, sizeof(st), WIFEXITED(c->status), WEXITSTATUS(c->status), WIFSIGNALED(c->status),
              WTERMSIG(c->status), c->status);
    snprintf(text, size, "%s by=%s", st, c->reaped == 2 ? "service" : "self");
    c->reaped = 0;
    return 1;
}

/* one journal line for a program that has ended, if its wait status is known */
void ended_noted(Child* c, const char* name)
{
    char st[48];
    if (status_text(c, st, sizeof(st)))
        journal_add("program %s end %s", name, st);
}

/* the last bytes of a file (at most n); how many were read, 0 on any failure */
static size_t file_tail(const char* path, char* out, size_t n)
{
    struct stat st;
    ssize_t r = 0;
    int fd = open(path, O_RDONLY);
    if (fd < 0)
        return 0;
    if (fstat(fd, &st) == 0 && S_ISREG(st.st_mode)) {
        off_t from = st.st_size > (off_t)n ? st.st_size - (off_t)n : 0;
        if (lseek(fd, from, SEEK_SET) == from)
            r = read(fd, out, n);
    }
    close(fd);
    return r > 0 ? (size_t)r : 0;
}

/* journal line "session N end kind=K session_ms=T exit=N|signal=N by=self|service" plus what nbt_carplay's log says
 * after "summary: "; log is the session's log when its last line may be a summary, else 0 */
void session_end_noted(unsigned session, const char* kind, long long ran_ms, Child* c, const char* log)
{
    char st[48], tail[NJ_SUMMARY_TAIL], summary[NJ_SUMMARY_MAX];
    if (!status_text(c, st, sizeof(st))) {
        journal_add("session %u end kind=%s not started or no wait status", session, kind);
        return;
    }
    summary[0] = 0;
    if (log) {
        char path[200];
        if (g_log_dir && log_kind(log) >= 0)   /* where log_place put it */
            snprintf(path, sizeof(path), "%s/%s", g_log_dir, log);
        else
            snprintf(path, sizeof(path), "%s", log);
        nj_summary(tail, file_tail(path, tail, sizeof(tail)), summary, sizeof(summary));
    }
    journal_add("session %u end kind=%s session_ms=%lld %s%s%s", session, kind, ran_ms, st, summary[0] ? " " : "",
                summary);
}
