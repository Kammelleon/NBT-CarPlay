/* SPDX-License-Identifier: GPL-3.0-only
 * host test of the log size guard of nbt_native_service.c with real files and writers; needs fork(), so Linux or QNX */

/* gcc -std=gnu99 -O1 -Wall -Wextra -I../.. test_native_guard_host.c -o test_native_guard_host -lrt
 * (cd <an empty folder> && <path>/test_native_guard_host)      exit 0 = every check passed */
#define JOURNAL_FILE "guard-test-journal.log"
#define GUARD_EVERY_MS 0
#define main service_main
#include "apps/supervisor/clock.c"
#include "apps/supervisor/journal.c"
#include "apps/supervisor/log_guard.c"
#include "apps/supervisor/program_logs.c"
#include "apps/supervisor/child.c"
#include "apps/supervisor/ended.c"
#include "apps/supervisor/status.c"
#include "apps/supervisor/android_usb.c"
#include "apps/supervisor/decoder.c"
#include "apps/supervisor/car_config.c"
#include "apps/supervisor/log_copy.c"
#include "apps/supervisor/log_cut.c"
#include "apps/supervisor/phone_ignored.c"
#include "apps/supervisor/phone_usb.c"
#include "apps/supervisor/words.c"
#include "apps/supervisor/android_chain.c"
#include "apps/supervisor/android_capture.c"
#include "apps/supervisor/android_session.c"
#include "apps/supervisor/carplay_session.c"
#include "apps/supervisor/phone_loop.c"
#include "apps/supervisor/decoder_mode.c"
#include "apps/supervisor/modes.c"
#include "apps/supervisor/environment.c"
#include "apps/supervisor/startup.c"
#include "apps/supervisor/finish.c"
#include "apps/supervisor/nbt_native_service.c"
#undef main

static int g_checks, g_failed;

static void check(int ok, const char* what)
{
    ++g_checks;
    if (!ok) {
        ++g_failed;
        printf("WRONG %s\n", what);
    }
}

static long long size_of(const char* name)
{
    struct stat st;
    return stat(name, &st) == 0 ? (long long)st.st_size : -1;
}

/* n bytes of log lines */
static void lines(int fd, long long n)
{
    static const char line[] = "12345.678 a line of a log, sixty-four bytes with its newline.. \n";
    while (n > 0) {
        size_t want = n < (long long)(sizeof(line) - 1) ? (size_t)n : sizeof(line) - 1;
        if (write(fd, line, want) != (ssize_t)want) {
            printf("WRONG the test could not write\n");
            exit(1);
        }
        n -= (long long)want;
    }
}

static GuardLog* entry(const char* name)
{
    int i;
    for (i = 0; i < GUARD_LOGS; ++i)
        if (!strcmp(g_logs[i].name, name))
            return &g_logs[i];
    return 0;
}

static int journal_has(const char* text)
{
    static char all[65536];
    size_t n = 0;
    FILE* f = fopen(JOURNAL_FILE, "r");
    if (f) {
        n = fread(all, 1, sizeof(all) - 1, f);
        fclose(f);
    }
    all[n] = 0;
    return strstr(all, text) != 0;
}

static char first_byte(const char* name)
{
    char c = 0;
    int fd = open(name, O_RDONLY);
    if (fd >= 0) {
        if (read(fd, &c, 1) != 1)
            c = 0;
        close(fd);
    }
    return c;
}

int main(void)
{
    int fd;
    GuardLog* e;
    unlink(JOURNAL_FILE);

    /* 1. an appending writer */
    fd = open("a.log", O_WRONLY | O_CREAT | O_TRUNC | O_APPEND, 0600);
    guard_add("a.log", 0);
    e = entry("a.log");
    check(fd >= 0 && e, "a.log is watched");
    lines(fd, 100000);
    log_guard();
    check(size_of("a.log") == 100000 && size_of("a.log.head") < 0, "below the limit: nothing happens");
    lines(fd, 40000);
    log_guard();
    check(size_of("a.log") == 0, "over the limit: the log is cut");
    check(size_of("a.log.head") == 140000 && first_byte("a.log.head") == '1', "  and all of it is in a.log.head");
    check(journal_has("log guard: a.log cut at 140000 bytes, 140000 kept in a.log.head"), "  and the journal says so");
    log_guard();
    check(size_of("a.log") == 0 && !e->off, "not written since: nothing happens");
    lines(fd, 640);
    log_guard();
    check(size_of("a.log") == 640 && first_byte("a.log") == '1', "the writer goes on at the new start");
    check(!e->off && e->cut_from == 0, "  and the guard keeps watching it");

    /* 2. faster than the limit between two looks: each look finds more than the cut before */
    lines(fd, 150000);
    log_guard();
    check(size_of("a.log") == 0 && size_of("a.log.1") == 150640 && size_of("a.log.head") == 140000,
          "a second cut goes to a.log.1, a.log.head stays");
    lines(fd, 200000);
    log_guard();
    check(size_of("a.log") == 0 && size_of("a.log.1") == 200000 && !e->off,
          "a log larger than at its last cut, written by appending: cut again, not switched off");
    lines(fd, 300000);
    log_guard();
    lines(fd, 300000);
    log_guard();
    check(size_of("a.log") == 0 && size_of("a.log.1") == 300000 && !e->off, "  and again and again");
    close(fd);

    /* 3. a writer that does not append */
    fd = open("b.log", O_WRONLY | O_CREAT | O_TRUNC, 0600);
    guard_add("b.log", 0);
    e = entry("b.log");
    lines(fd, 140000);
    log_guard();
    check(size_of("b.log") == 0 && size_of("b.log.head") == 140000, "no O_APPEND: the first cut is made");
    lines(fd, 64);
    check(size_of("b.log") == 140064 && first_byte("b.log") == 0, "  its writer goes on at the old place (a gap before it)");
    log_guard();
    check(e->off && size_of("b.log") == 140064 && size_of("b.log.1") < 0, "  the guard sees the gap: never rotated again");
    check(journal_has("log guard: b.log (140064 bytes) begins with a gap after a cut at 140000"), "  and the journal says so");
    lines(fd, 200000);
    log_guard();
    check(size_of("b.log") == 340064 && size_of("b.log.1") < 0, "  also when it grows on");
    close(fd);

    /* 4. the copy cannot be written: the cut is made all the same */
    fd = open("c.log", O_WRONLY | O_CREAT | O_TRUNC | O_APPEND, 0600);
    guard_add("c.log", 0);
    e = entry("c.log");
    check(mkdir("c.log.head", 0700) == 0, "a folder stands where the copy would go");
    lines(fd, 140000);
    log_guard();
    check(size_of("c.log") == 0 && !e->off, "the copy fails: the log is cut all the same");
    check(journal_has("log guard: c.log cut at 140000 bytes, its text could not be copied to c.log.head"),
          "  and the journal says so");
    lines(fd, 64);
    log_guard();
    check(!e->off && size_of("c.log") == 64, "  and the guard keeps watching it");
    close(fd);
    rmdir("c.log.head");

    /* 5. a very large log: the copy is bounded; <name>.head holds the beginning, <name>.1 the end */
    fd = open("d.log", O_WRONLY | O_CREAT | O_TRUNC | O_APPEND, 0600);
    guard_add("d.log", 0);
    lines(fd, GUARD_COPY_BYTES + 100000);
    log_guard();
    check(size_of("d.log") == 0 && size_of("d.log.head") == GUARD_COPY_BYTES, "a log far over the limit: a bounded copy");
    lines(fd, GUARD_COPY_BYTES + 99968);
    if (write(fd, "THE END OF THE LOG BEFORE ITS CUT\n", 34) != 34)
        return 1;
    log_guard();
    check(size_of("d.log") == 0 && size_of("d.log.1") == GUARD_COPY_BYTES, "  the same at a later cut");
    {
        char end[35];
        int in = open("d.log.1", O_RDONLY);
        memset(end, 0, sizeof(end));
        if (in >= 0) {
            if (lseek(in, -34, SEEK_END) < 0 || read(in, end, 34) != 34)
                end[0] = 0;
            close(in);
        }
        check(!strcmp(end, "THE END OF THE LOG BEFORE ITS CUT\n"), "  and d.log.1 holds the log's end, not its beginning");
    }
    close(fd);

    /* 5b. the first byte cannot be read at one look: nothing is decided, the next look goes on */
    fd = open("f.log", O_WRONLY | O_CREAT | O_TRUNC | O_APPEND, 0600);
    guard_add("f.log", 0);
    e = entry("f.log");
    lines(fd, 140000);
    log_guard();
    lines(fd, 64);
    chmod("f.log", 0);
    if (guard_gap("f.log") < 0) {   /* not as root: a file without read permission cannot be opened */
        log_guard();
        check(!e->off && e->cut_from == 140000, "the first byte cannot be read: not switched off, still to be decided");
        chmod("f.log", 0600);
        log_guard();
        check(!e->off && e->cut_from == 0, "  readable again: decided, the guard keeps watching it");
    } else {
        chmod("f.log", 0600);
        printf("note  the unreadable-file case was skipped (this user reads every file)\n");
    }
    close(fd);

    /* 6. a log whose program is gone is left as it is */
    {
        pid_t pid = fork();
        int st;
        if (!pid) {
            setpgid(0, 0);
            _exit(0);
        }
        setpgid(pid, pid);
        waitpid(pid, &st, 0);
        fd = open("e.log", O_WRONLY | O_CREAT | O_TRUNC | O_APPEND, 0600);
        guard_add("e.log", pid);
        lines(fd, 140000);
        log_guard();
        check(size_of("e.log") == 140000 && size_of("e.log.head") < 0, "the program is gone: its log stays whole");
        close(fd);
    }

    /* 7. a new log of a known name: the old parts go */
    guard_add("a.log", 0);
    check(size_of("a.log.head") < 0 && size_of("a.log.1") < 0, "a log starts again: the parts of the one before are gone");

    printf("%d checks, %d failed\n", g_checks, g_failed);
    return g_failed != 0;
}
