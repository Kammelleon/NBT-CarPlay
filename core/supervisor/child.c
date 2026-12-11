/* SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0 */
/* the programs the supervisor starts: start, look and stop */
#include <sys/types.h>
#include <sys/wait.h>
#include <fcntl.h>
#include <unistd.h>
#include <signal.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>

#include "core/supervisor/child.h"
#include "core/base/clock.h"
#include "core/supervisor/log_guard.h"
#include "core/supervisor/program_logs.h"

/* 1 while the child runs; reaps it (pid = 0) once it has ended */
int child_alive(Child* c)
{
    int s;
    pid_t r;
    if (!c->pid)
        return 0;
    if (c->adopted) {
        if (kill(c->pid, 0) == 0)
            return 1;
        c->pid = 0;
        c->adopted = 0;
        return 0;
    }
    r = waitpid(c->pid, &s, WNOHANG);
    if (r == c->pid) {
        c->pid = 0;
        c->status = s;
        c->reaped = 1;
        return 0;
    }
    return r == 0;
}

/* stop a child and its whole process group: SIGTERM, up to 5 s grace, then SIGKILL */
void child_end(Child* c)
{
    long long until;
    if (!child_alive(c))
        return;
    kill(-c->pid, SIGTERM);
    until = clock_ms() + 5000;
    while (child_alive(c) && clock_ms() < until)
        usleep(20000);
    if (child_alive(c)) {
        pid_t r = -1;
        kill(-c->pid, SIGKILL);
        while (!c->adopted && (r = waitpid(c->pid, &c->status, 0)) < 0 && errno == EINTR) {
        }
        c->reaped = r == c->pid;
        c->pid = 0;
        c->adopted = 0;
    }
    if (c->reaped)
        c->reaped = 2;
}

/* start args[0] in its own process group, stdin from input (or /dev/null), stdout+stderr to log (or /dev/null).
 * A log is written with O_APPEND and watched by log_guard; it begins with log_place's line. */
Child child_spawn(char* const args[], const char* input, const char* log)
{
    Child c = {0, 0, 0, 0};
    char path[200], head[400];
    if (log)
        log = log_place(args, log, path, sizeof(path), head, sizeof(head));
    c.pid = fork();
    if (!c.pid) {
        int fd;
        if (setpgid(0, 0))
            _exit(125);
        signal(SIGINT, SIG_DFL);
        signal(SIGTERM, SIG_DFL);
        fd = open(input ? input : "/dev/null", O_RDONLY);
        if (fd < 0)
            _exit(126);
        dup2(fd, 0);
        if (fd > 2)
            close(fd);
        fd = open(log ? log : "/dev/null", O_WRONLY | O_CREAT | O_TRUNC | (log ? O_APPEND : 0), 0600);
        if (fd < 0)
            _exit(126);
        if (log && write(fd, head, strlen(head)) < 0) {
        }
        dup2(fd, 1);
        dup2(fd, 2);
        if (fd > 2)
            close(fd);
        execv(args[0], args);
        _exit(127);
    }
    if (c.pid < 0)
        c.pid = 0;
    else {
        setpgid(c.pid, c.pid);
        if (log && !strchr(log, '/'))   /* a log in RAM; a persistent one (log_place) is log_trim's */
            guard_add(log, c.pid);
    }
    return c;
}

/* child_spawn into *c with LD_LIBRARY_PATH set to path for the fork, set back to the Cinemo path after *c is set */
void spawn_with_libraries(Child* c, const char* path, char* const args[], const char* log)
{
    setenv("LD_LIBRARY_PATH", path, 1);
    *c = child_spawn(args, 0, log);
    setenv("LD_LIBRARY_PATH", CINEMO_LIBRARY_PATH, 1);
}
