/* native_service: the supervisor of Android Auto on the NBT (installed as NbtAndroidAutoRT/native_service).
 *
 * Started by boot.sh in /fs/ram3/nbt-aa-native (RAM). It owns only its own child processes and RAM files; the stock
 * io-nme media service and the HMI are never signalled.
 *
 * What it does, in a loop for as long as it runs:
 *   1. find exactly one phone on USB (find_phone)
 *   2. switch it to Android Open Accessory mode   (oneplus_native --switch-aa <bus> <device>)
 *   3. start the video chain for one session:
 *        fifo_http      serves annexb.fifo (H.264 from the phone) on http://127.0.0.1:18765
 *        decode_runner  plays that URL with the stock Cinemo player into the stock video window
 *        nbt_hwvideo    asks VideoApp (MOST) to show that window in front of iDrive
 *   4. run the Android Auto session                (oneplus_native --capture-video <bus> <device>)
 *   5. when the session ends, stop the chain and start over.
 * nbt_knob (iDrive controller) and accessory_window (keeps the stock USB stack away from the phone) run for the whole
 * service life.
 *
 * Behaviour switches are files in the runtime directory (written by boot.sh / the HMI plugin):
 *   hw.mode     hardware video path (the normal mode today)
 *   center800   phone canvas 800x480 1:1 in the middle of the display      split800  same, at the left edge
 *   anamorph    phone canvas 800x480 stretched 1.6x horizontally ("wide")  res720    1280x720 canvas, cropped
 *   gate.mode   only touch the phone after the HMI page was opened
 *   decoder.mode  with nbt_decoder present (boot.sh: always, unless decoder.off in the package): it decodes and shows
 *               the picture instead of fifo_http + decode_runner + nbt_hwvideo; decoder.60fps = ask the phone for 60 fps
 *               (boot.sh: unless decoder.30fps)
 *   peer.pin    pin the phone's TLS certificate instead of checking the chain
 *   shadow.path, wal.args   old experimental modes (see experiments/), not used by the installed package
 *
 * Status for the HMI: status.txt (private) and /fs/ram3/nbt-aa-state (world readable), see report().
 * Logs: the children's logs and native.log in the runtime directory (RAM), kept small by log_guard() and old_logs();
 * sessions.log in the package folder (flash): one line per session start and end, see journal().
 * Exit status: 2 = wrong arguments, not root, runtime directory missing or service already running; otherwise 0.
 */
#include <sys/types.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <fcntl.h>
#include <unistd.h>
#include <signal.h>
#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <dirent.h>

#include "nbt_journal.h"

#define RUNTIME_DIR "/fs/ram3/nbt-aa-native"
#define HMI_STATE_FILE "/fs/ram3/nbt-aa-state"
#define HMI_STEP_FILE "/fs/ram3/nbt-aa-step"
#define HMI_REQUEST_FILE "/fs/ram3/nbt-aa-request"
/* "Connect automatically" unticked in iDrive's menu (aa_entry_plugin, 2026-11-27): the package's gate-on, looked at
 * before every connection, so the setting applies without a restart */
#define GATE_FILE "/var/opt/hmi/data/rw/NbtAndroidAutoRT/gate-on"
#define CINEMO_LIBRARY_PATH "/opt/mm/lib/cinemo:/opt/mm/lib:/lib:/usr/lib"
#define SYSTEM_LIBRARY_PATH "/opt/sys/lib:/lib:/usr/lib"
#define DECODER_LIBRARY_PATH "/proc/boot:/lib:/usr/lib:/opt/sys/lib"

static volatile sig_atomic_t stopping;

static void stopped(int signal_number)
{
    (void)signal_number;
    stopping = 1;
}

static long long ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (long long)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

/* ---- session journal on flash ------------------------------------------------------------------------------------ */

/* sessions.log in the package folder (flash): one short line per event, "<seconds since boot> <text>" (nbt_journal.h),
 * so that a session's start and end survive a reset of the head unit; the RAM logs do not. The installer's "Save
 * diagnostic logs" collects it and sessions.log.1.
 * Bounds: a file over 32 KB is renamed to sessions.log.1 before the next line (two files at most), and at most 30
 * lines are written in any minute (the rest is counted, the next written line says how many).
 * Opened, written with one write() and closed for every line: no descriptor of it is open across a fork(), and the
 * rename needs nothing reopened. No fsync(): how long one takes on this flash is not known and the "session N start"
 * line is written on the way to a connection; the disk drivers write delayed data after 2 s (delwri=2 on the head
 * unit), and a session's start is written well before its first picture (GitHub #82: a reset about 6 s after that).
 * How long a line takes to write is NOT measured on the head unit: a write of JOURNAL_SLOW_MS or more is followed by
 * one line with its length, so the logs from cars show it.
 * Every failure is ignored: the journal never stops or ends the service. No phone name, serial number, MAC address or
 * VIN is ever written here. */
#ifndef JOURNAL_FILE /* a host test writes somewhere else */
#define JOURNAL_FILE "/var/opt/hmi/data/rw/NbtAndroidAutoRT/sessions.log"
#endif
#define JOURNAL_MAX_BYTES 32768
#define JOURNAL_SLOW_MS 50 /* a line that took this long to write is followed by a line that says so */

static void journal(const char* format, ...) __attribute__((format(printf, 1, 2)));

static void journal(const char* format, ...)
{
    static NjLimit limit;
    static int slow_note;
    char text[NJ_LINE], line[NJ_LINE];
    struct stat st;
    va_list ap;
    unsigned not_written = 0;
    long long now = ms(), took;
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
    took = ms() - now;
    if (took >= JOURNAL_SLOW_MS && !slow_note) {
        slow_note = 1;
        journal("journal: the line before this one took %lld ms to write", took);
        slow_note = 0;
    }
}

/* ---- size guard for the logs in RAM ------------------------------------------------------------------------------ */

/* The runtime directory is a RAM disk shared with the car's own programs, and a program that logs in a loop could fill
 * it. So every log this service gives a child (spawn) and its own native.log (own_log_appends) is opened with O_APPEND
 * and looked at every 5 s (log_guard, from report): one over 128 KB is copied to <name>.1 (the first time: to
 * <name>.head, so a log's beginning is kept) and cut to 0 bytes (open with O_TRUNC, as spawn does). The program that
 * writes it keeps its descriptor and goes on at the new end.
 * NOT verified on the head unit's RAM file system: that an O_APPEND writer really goes on at the new end after the
 * cut. A writer that does not goes on at its old place, and everything before that place is a gap that reads as zero
 * bytes. So once a cut file has been written again its first byte is read: a zero byte means "not appended", and
 * that file is never rotated again (one journal line). A log that simply grows fast begins with text and is cut
 * again and again, which is what the guard is for. The same "never again" after a cut that failed.
 * RAM comes before the log's text: a copy that cannot be written (RAM disk full) does not stop the cut, and at most
 * GUARD_COPY_BYTES are copied, however large the file got between two looks (<name>.head: the log's beginning,
 * <name>.1: its end). What the program writes between the end of the copy and the cut is lost (the copy runs to the
 * file's end, so that is a moment). A first byte that cannot be read decides nothing: the next look asks again.
 * One journal line for a log's first cut, for a cut that took GUARD_SLOW_MS or more and for one whose copy failed or
 * was bounded: GUARD_SAID lines per log at most.
 * A log whose program is gone is left as it is: it cannot grow, and its end stays where it is looked for.
 * Logs of one session, "<kind>-<N>.log": when a session starts, those of sessions older than the last two are deleted
 * with their parts (old_logs). */
#define GUARD_MAX_BYTES 131072
#define GUARD_COPY_BYTES (4 * GUARD_MAX_BYTES)
#define GUARD_SLOW_MS 50
#define GUARD_SAID 8
#ifndef GUARD_EVERY_MS /* a host test looks without waiting */
#define GUARD_EVERY_MS 5000
#endif

typedef struct {
    char name[40];      /* in the runtime directory; "" = free entry */
    pid_t group;        /* process group of the program that writes it (spawn); 0 = this service (native.log) */
    size_t kind;        /* "<kind>-<N>.log": the length of "<kind>-"; 0 = a log for the whole run */
    unsigned session;   /* its N */
    int head;           /* <name>.head is written: the next copy goes to <name>.1 */
    int off;            /* never rotated again */
    long long cut_from; /* size at the last cut until the file has been written again and looked at; 0 = no cut open */
    int said;           /* journal lines about its cuts so far: GUARD_SAID at most, a log cut every 5 s is no news */
} GuardLog;

static GuardLog g_logs[32];
#define GUARD_LOGS ((int)(sizeof(g_logs) / sizeof(g_logs[0])))

/* a log starts (again): entry for it, and the parts of an earlier log of this name go */
static void guard_add(const char* name, pid_t group)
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
            journal("log guard: no free entry, %s is not watched", name);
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

/* One file into another (overwritten), from the byte at `skip` to its end as it is when the copy gets there, but never
 * more than most bytes. Returns the bytes copied, -1 if the copy is not complete (it is removed then). */
static long long guard_copy(const char* from, const char* to, long long skip, long long most)
{
    static char b[8192];
    long long done = 0;
    int in, out, bad = 0;
    in = open(from, O_RDONLY);
    if (in < 0)
        return -1;
    if (skip > 0 && lseek(in, (off_t)skip, SEEK_SET) != (off_t)skip) {
        close(in);
        return -1;
    }
    out = open(to, O_WRONLY | O_CREAT | O_TRUNC, 0600);
    if (out < 0) {
        close(in);
        return -1;
    }
    while (done < most) {
        size_t want = most - done < (long long)sizeof(b) ? (size_t)(most - done) : sizeof(b);
        ssize_t r = read(in, b, want);
        if (r == 0)
            break;
        if (r < 0 || write(out, b, (size_t)r) != r) {
            bad = 1;
            break;
        }
        done += r;
    }
    close(out);
    close(in);
    if (bad) {
        unlink(to);
        return -1;
    }
    return done;
}

/* The file's first byte: 1 = a zero byte, 0 = anything else, -1 = it could not be read just now */
static int guard_gap(const char* name)
{
    char c = 0;
    int fd = open(name, O_RDONLY);
    ssize_t r;
    if (fd < 0)
        return -1;
    r = read(fd, &c, 1);
    close(fd);
    return r != 1 ? -1 : c == 0;
}

static void log_guard(void)
{
    static long long last;
    long long now = ms();
    int i;
    if (now - last < GUARD_EVERY_MS)
        return;
    last = now;
    for (i = 0; i < GUARD_LOGS; ++i) {
        GuardLog* e = &g_logs[i];
        char part[sizeof(e->name) + 8];
        struct stat st;
        long long size, kept, began, took;
        int fd;
        if (!e->name[0] || e->off || stat(e->name, &st) != 0 || !S_ISREG(st.st_mode))
            continue;
        size = (long long)st.st_size;
        if (e->cut_from && size > 0) {   /* written again since the cut */
            const int gap = guard_gap(e->name);
            if (gap < 0)
                continue;   /* not readable just now: nothing is decided and nothing cut, the next look asks again */
            if (gap) {
                e->off = 1;
                journal("log guard: %s (%lld bytes) begins with a gap after a cut at %lld, no longer rotated",
                        e->name, size, e->cut_from);
                continue;
            }
            e->cut_from = 0;
        }
        if (size <= GUARD_MAX_BYTES)
            continue;
        if (e->group && kill(-e->group, 0) != 0)
            continue; /* its program is gone */
        began = ms();
        snprintf(part, sizeof(part), "%s.%s", e->name, e->head ? "1" : "head");
        /* of a log far over the limit: <name>.head gets its beginning, <name>.1 its end */
        kept = guard_copy(e->name, part, e->head && size > GUARD_COPY_BYTES ? size - GUARD_COPY_BYTES : 0,
                          GUARD_COPY_BYTES);
        if (stat(e->name, &st) == 0)
            size = (long long)st.st_size;
        fd = open(e->name, O_WRONLY | O_TRUNC);
        if (fd < 0) {
            e->off = 1;
            journal("log guard: %s not cut (errno %d), no longer rotated", e->name, errno);
            continue;
        }
        close(fd);
        took = ms() - began;
        if (e->said < GUARD_SAID && (kept < 0 || !e->head || took >= GUARD_SLOW_MS || kept >= GUARD_COPY_BYTES)) {
            ++e->said;
            if (kept < 0)
                journal("log guard: %s cut at %lld bytes, its text could not be copied to %s", e->name, size, part);
            else
                journal("log guard: %s cut at %lld bytes, %lld kept in %s, %lld ms", e->name, size, kept, part, took);
        }
        if (kept >= 0)
            e->head = 1;
        e->cut_from = size;
    }
}

/* A new session starts: the logs of sessions older than the last two are deleted, with their .1 and .head parts. Only
 * logs this run of the service created (they are in g_logs), by their exact names; no look into the directory.
 * Two kinds of log stay whatever their age:
 *   - the newest of each kind: boot.sh's keep() copies the newest capture-, decoder-, hwvideo-, nbt_decoder- and
 *     carplay- log to flash. An nbt_decoder that outlives its session is covered by this too: decoder_ready starts
 *     another one, with a newer log, only after it has ended.
 *   - one whose program's process group still exists (kill(-group, 0)): somebody may still write it. */
static void old_logs(unsigned session)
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

/* native.log: boot.sh starts the service with ">$R/native.log 2>&1", without O_APPEND, and log_guard may only cut a
 * file that is written with O_APPEND. So stdout and stderr are opened again on it with O_APPEND, each only if it is
 * that very file now (same device and file number), and only then is native.log watched. */
static void own_log_appends(void)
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

/* ---- child processes ------------------------------------------------------------------------------------------- */

typedef struct {
    pid_t pid; /* 0 = not running */
    int status;
    int adopted; /* not our child: nbt_decoder kept from the previous service run (keep_decoder) */
    int reaped;  /* status is its wait status and not in the journal yet: 1 = it ended by itself, 2 = end() ended it */
} Child;

/* 1 while the child runs; reaps it (pid = 0) once it has ended */
static int alive(Child* c)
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
static void end(Child* c)
{
    long long until;
    if (!alive(c))
        return;
    kill(-c->pid, SIGTERM);
    until = ms() + 5000;
    while (alive(c) && ms() < until)
        usleep(20000);
    if (alive(c)) {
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

/* For the journal: the wait status of a child that has ended, once: "exit=N" or "signal=N", then "by=self" (it was
 * found ended) or "by=service" (end() ended it: signal=15 is then our own SIGTERM). 0 when there is none: never
 * started, still running, not our child (adopted), waitpid failed, or already written. */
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
static void noted(Child* c, const char* name)
{
    char st[48];
    if (status_text(c, st, sizeof(st)))
        journal("program %s end %s", name, st);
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

static const char* g_log_dir;          /* both further down, with the programs' logs */
static int log_kind(const char* name);

/* Journal line for the end of a session's program (nbt_carplay or oneplus_native --capture-video), after end():
 *   session N end kind=K session_ms=T exit=N|signal=N by=self|service [what nbt_carplay's log says after "summary: "]
 * log: that session's log if its last line may be a summary (nbt_carplay), else 0. */
static void session_end_noted(unsigned session, const char* kind, long long ran_ms, Child* c, const char* log)
{
    char st[48], tail[NJ_SUMMARY_TAIL], summary[NJ_SUMMARY_MAX];
    if (!status_text(c, st, sizeof(st))) {
        journal("session %u end kind=%s not started or no wait status", session, kind);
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
    journal("session %u end kind=%s session_ms=%lld %s%s%s", session, kind, ran_ms, st, summary[0] ? " " : "", summary);
}

/* ---- the programs' logs ------------------------------------------------------------------------------------------
 * Each log starts with one line saying what wrote it (user 2026-12-07: "so we know what we are debugging"): the log's
 * name, the date, the package version and slot (NBT_AA_VERSION / NBT_AA_SLOT, from boot.sh) and the command line.
 * Persistent logging (Advanced > Logging, user 2026-12-07, off by default; boot.sh sets NBT_AA_LOG_DIR to the package's
 * logs folder when it is on): the session programs' logs (LOG_KINDS) go there instead of RAM, written as they happen,
 * so they survive a crash or a sudden restart of the head unit (car 2026-12-07: a graphics driver crash, and the
 * session's logs were gone with the RAM). That folder and the one of the start before (logs.prev, boot.sh) are kept
 * under LOG_LIMIT: before each session log is opened, the oldest session logs go first (never the newest of a kind,
 * which may still be written). About 4 KB a minute per CarPlay session (car 2026-12-03), so the limit is rarely met. */
#define LOG_LIMIT (20LL * 1024 * 1024)
static const char* const LOG_KINDS[] = {"carplay-", "nbt_decoder-", "capture-", "decoder-", "hwvideo-"};
#define LOG_KIND_COUNT ((int)(sizeof(LOG_KINDS) / sizeof(LOG_KINDS[0])))
static const char* g_log_dir;                 /* NBT_AA_LOG_DIR, or 0: every log in RAM (the runtime directory) */
static char g_log_newest[LOG_KIND_COUNT][48]; /* the newest log of each kind, kept by log_trim */

static int log_kind(const char* name)
{
    int k;
    for (k = 0; name && k < LOG_KIND_COUNT; ++k)
        if (!strncmp(name, LOG_KINDS[k], strlen(LOG_KINDS[k])) && strstr(name, ".log"))
            return k;
    return -1;
}

/* the size of the regular files in a folder, and its oldest session log that may go (name into oldest, its time) */
static long long log_scan(const char* dir, int prev, char* oldest, size_t size, time_t* when)
{
    long long total = 0;
    DIR* d = opendir(dir);
    struct dirent* e;
    char path[320];
    struct stat st;
    while (d && (e = readdir(d))) {
        int k = log_kind(e->d_name);
        snprintf(path, sizeof(path), "%s/%s", dir, e->d_name);
        if (stat(path, &st) || !S_ISREG(st.st_mode))
            continue;
        total += st.st_size;
        if (k < 0 || (!prev && !strcmp(e->d_name, g_log_newest[k])))
            continue;
        if (!oldest[0] || st.st_mtime < *when) {
            snprintf(oldest, size, "%s", path);
            *when = st.st_mtime;
        }
    }
    if (d)
        closedir(d);
    return total;
}

static void log_trim(void)
{
    char prev[200];
    snprintf(prev, sizeof(prev), "%s.prev", g_log_dir);
    for (;;) {
        char oldest[320] = "";
        time_t when = 0;
        long long total = log_scan(prev, 1, oldest, sizeof(oldest), &when);
        if (!oldest[0])   /* the folder before goes first */
            total += log_scan(g_log_dir, 0, oldest, sizeof(oldest), &when);
        else {
            char unused[320] = "";
            time_t t = 0;
            total += log_scan(g_log_dir, 0, unused, sizeof(unused), &t);
        }
        if (total <= LOG_LIMIT)
            return;
        if (!oldest[0]) {
            printf("[native] logs: %lld bytes, over the limit, but only the newest session logs are left\n", total);
            return;
        }
        printf("[native] logs: %lld bytes, over the limit: %s removed\n", total, oldest);
        if (unlink(oldest))
            return;
    }
}

/* where log goes (RAM, or the persistent folder for a session log) and the line it starts with */
static const char* log_place(char* const args[], const char* log, char* path, size_t size, char* head, size_t hsize)
{
    const int k = log_kind(log);
    const char* version = getenv("NBT_AA_VERSION");
    const char* slot = getenv("NBT_AA_SLOT");
    time_t now = time(0);
    char date[32] = "";
    size_t n;
    int i;
    snprintf(path, size, "%s", log);
    if (g_log_dir && k >= 0) {
        snprintf(g_log_newest[k], sizeof(g_log_newest[k]), "%s", log);
        log_trim();
        snprintf(path, size, "%s/%s", g_log_dir, log);
    }
    strftime(date, sizeof(date), "%Y-%m-%d %H:%M:%S", gmtime(&now));
    n = (size_t)snprintf(head, hsize, "=== %s %s UTC, version %s (%s)%s:", log, date, version ? version : "unknown",
                         slot ? slot : "no slot", g_log_dir && k >= 0 ? ", persistent" : "");
    for (i = 0; args[i] && n < hsize; ++i)
        n += (size_t)snprintf(head + n, hsize - n, " %s", args[i]);
    if (n < hsize)
        snprintf(head + n, hsize - n, "\n");
    else
        head[hsize - 2] = '\n';
    return path;
}

/* start args[0] in its own process group, stdin from input (or /dev/null), stdout+stderr to log (or /dev/null).
 * A log is written with O_APPEND and watched by log_guard; it begins with log_place's line. */
static Child spawn(char* const args[], const char* input, const char* log)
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

/* ---- status for the HMI page ------------------------------------------------------------------------------------ */

/* The private status.txt plus a world-readable copy /fs/ram3/nbt-aa-state ("state=..", "phone=0|1") for the HMI plugin
 * (aa_entry_plugin). Rewritten at least every 2 s while the service runs, so a stale file means "service down".
 * States: waiting_for_phone, several_devices, waiting_for_hmi, connecting, unsupported_device, replug_required,
 *         starting_decoder, running, draining, stopped. */
static int g_phone_present;
static int g_phone_kind; /* the found phone: 0 none / several, 1 Android, 2 iPhone (or the CarPlay bridge board) */
static int g_reboot; /* reboot.required: the picture comes back only after a reboot (decoder_ready) */
static long long g_last_report;
static char g_last_state[32];

static void report(const char* state, unsigned session)
{
    FILE* f = fopen("status.tmp", "w");
    if (f) {
        fprintf(f, "pid=%d\nstate=%s\nsession=%u\nphone=%d\nreboot=%d\n", (int)getpid(), state, session,
                g_phone_present, g_reboot);
        fclose(f);
        rename("status.tmp", "status.txt");
    }
    f = fopen(HMI_STATE_FILE ".tmp", "w");
    if (f) {
        fprintf(f, "state=%s\nphone=%d\nsession=%u\nreboot=%d\nkind=%s\n", state, g_phone_present, session, g_reboot,
                g_phone_kind == 2 ? "carplay" : g_phone_kind == 1 ? "android" : "none");
        fclose(f);
        chmod(HMI_STATE_FILE ".tmp", 0644);
        rename(HMI_STATE_FILE ".tmp", HMI_STATE_FILE);
    }
    {
        /* The guard for the logs in RAM runs when a state is reported again (every state is, at least every few
         * seconds), not when the state changes: around a change the service measures time (how long a run of
         * nbt_carplay took decides "ended early"), and what a cut takes must not be part of that. */
        const int again = !strcmp(g_last_state, state);
        snprintf(g_last_state, sizeof(g_last_state), "%s", state);
        g_last_report = ms();
        if (again)
            log_guard();
    }
    /* the session's stage (step below) belongs to a session: gone when there is none */
    if (strcmp(state, "connecting") && strcmp(state, "starting_decoder") && strcmp(state, "running") &&
        strcmp(state, "switch_reboot"))
        unlink(HMI_STEP_FILE);
}

/* The session's stage for the HMI page (2026-12-07): one line in /fs/ram3/nbt-aa-step, replaced at each stage; the
 * session programs (nbt_carplay, oneplus_native) go on writing it, "ready" once the first picture arrived (the page then
 * shows "Device connected"). Removed when native_service's state leaves the session (report). */
static void step(const char* what)
{
    FILE* f = fopen(HMI_STEP_FILE ".tmp", "w");
    printf("[native] step: %s\n", what);
    if (!f)
        return;
    fprintf(f, "%s\n", what);
    fclose(f);
    chmod(HMI_STEP_FILE ".tmp", 0644);
    rename(HMI_STEP_FILE ".tmp", HMI_STEP_FILE);
}

static void keep_reported(unsigned session)
{
    if (ms() - g_last_report >= 2000)
        report(g_last_state, session);
}

/* ---- phone detection --------------------------------------------------------------------------------------------- */

/* Generic phone detection (any Android phone, no list): every USB device except
 *   - the head unit's own devices: PEIKER telematics 2239:f004 (vendor 0x2239) is always on bus 0 address 1
 *   - Apple (0x05ac, no Android Auto), hubs (class 0x09), communication/HID/audio/mass-storage/video device classes
 *   - devices that already answered the AOA probe with "not supported" (ignored until they are unplugged)
 * is a candidate. Accessory mode is 18d1:2d00, or 18d1:2d01 with USB debugging on. Exactly one candidate is required. */
#define USB_VENDOR_PEIKER 0x2239
#define USB_VENDOR_APPLE 0x05ac
#define USB_VENDOR_GOOGLE 0x18d1
#define AOA_PRODUCT_ACCESSORY 0x2d00
#define AOA_PRODUCT_ACCESSORY_ADB 0x2d01
#define PHONE_NONE 0
#define PHONE_NORMAL 1    /* a candidate phone in its normal USB mode: has to be switched to accessory mode */
#define PHONE_ACCESSORY 2 /* already in Android Open Accessory mode: ready for the session */
#define PHONE_CARPLAY 3   /* an iPhone, CarPlay mode on: nbt_carplay takes it */
#define PHONE_BRIDGE 4    /* the wireless CarPlay bridge board (docs/WIRELESS-BRIDGE.md): nbt_carplay --wireless */
#define USB_VENDOR_LINUX 0x1d6b /* the board's USB gadget 1d6b:0104 */
#define BRIDGE_PRODUCT 0x0104

/* CarPlay mode (2026-11-23, docs/CARPLAY.md): with nbt_carplay in the runtime directory, decoder mode and no
 * carplay.off, an Apple device is a candidate too; otherwise Apple devices are left alone as before */
static int g_carplay;

typedef struct {
    int bus, addr;
    unsigned v, p; /* USB vendor and product id */
} UsbDev;

static UsbDev g_ignored[8];
static int g_ignored_n;

static int ignored(const UsbDev* u)
{
    int i;
    for (i = 0; i < g_ignored_n; ++i)
        if (g_ignored[i].bus == u->bus && g_ignored[i].addr == u->addr && g_ignored[i].v == u->v &&
            g_ignored[i].p == u->p)
            return 1;
    return 0;
}

static void ignore_dev(int bus, int addr, unsigned v, unsigned p)
{
    if (g_ignored_n < 8) {
        UsbDev u = {bus, addr, v, p};
        g_ignored[g_ignored_n++] = u;
    }
}

static unsigned found_v, found_p; /* vendor/product of the last normal-mode candidate (for NBT_PHONE_ID) */
static unsigned found_aoa;        /* product id of the last accessory-mode device (0x2d00 or 0x2d01) */

/* Parses the output of the QNX "usb" tool. Returns PHONE_NORMAL / PHONE_ACCESSORY with *bus / *device set when exactly
 * one candidate is present, else PHONE_NONE. Also updates g_phone_present (any candidate seen). */
static int find_phone(int* bus, int* device)
{
    FILE* f = popen("LD_LIBRARY_PATH=/lib:/usr/lib:/opt/sys/lib usb", "r");
    char line[256];
    int b = -1, result = 0, matches = 0, n = 0, i, j;
    UsbDev dev[16];
    unsigned cls[16];
    int have_cls[16];
    if (!f)
        return 0;
    while (fgets(line, sizeof(line), f)) {
        int d;
        unsigned x;
        if (sscanf(line, "USB %d", &b) == 1)
            continue;
        if (sscanf(line, "Device Address : %d", &d) == 1) {
            if (n < 16 && b >= 0 && d > 0) {
                dev[n].bus = b;
                dev[n].addr = d;
                dev[n].v = dev[n].p = 0;
                cls[n] = 0;
                have_cls[n] = 0;
                ++n;
            }
            continue;
        }
        if (!n)
            continue;
        if (sscanf(line, "Vendor : 0x%x", &x) == 1)
            dev[n - 1].v = x;
        else if (sscanf(line, "Product : 0x%x", &x) == 1)
            dev[n - 1].p = x;
        else if (!have_cls[n - 1] && sscanf(line, "Class : 0x%x", &x) == 1) {
            cls[n - 1] = x; /* the first Class line is the device class */
            have_cls[n - 1] = 1;
        }
    }
    pclose(f);

    /* forget ignored devices that are gone */
    for (i = 0; i < g_ignored_n;) {
        int seen = 0;
        for (j = 0; j < n; ++j)
            if (dev[j].bus == g_ignored[i].bus && dev[j].addr == g_ignored[i].addr && dev[j].v == g_ignored[i].v &&
                dev[j].p == g_ignored[i].p)
                seen = 1;
        if (seen)
            ++i;
        else
            g_ignored[i] = g_ignored[--g_ignored_n];
    }

    g_phone_present = 0;
    for (i = 0; i < n; ++i) {
        UsbDev* u = &dev[i];
        int type = PHONE_NONE;
        unsigned c = cls[i];
        if (!u->v || !u->p || u->v == USB_VENDOR_PEIKER || (u->v == USB_VENDOR_APPLE && !g_carplay))
            continue;
        /* audio, communication, HID, mass storage, hub, video (not the bridge board, whatever its class) */
        if ((c == 0x01 || c == 0x02 || c == 0x03 || c == 0x08 || c == 0x09 || c == 0x0e) &&
            !(u->v == USB_VENDOR_LINUX && u->p == BRIDGE_PRODUCT))
            continue;
        if (u->v == USB_VENDOR_APPLE) {
            if (!ignored(u))
                type = PHONE_CARPLAY;
        } else if (u->v == USB_VENDOR_LINUX && u->p == BRIDGE_PRODUCT) {
            if (!g_carplay)
                continue;
            type = PHONE_BRIDGE;
        } else if (u->v == USB_VENDOR_GOOGLE && (u->p == AOA_PRODUCT_ACCESSORY || u->p == AOA_PRODUCT_ACCESSORY_ADB))
            type = PHONE_ACCESSORY;
        else if (!ignored(u))
            type = PHONE_NORMAL;
        if (!type)
            continue;
        g_phone_present = 1;
        ++matches;
        *bus = u->bus;
        *device = u->addr;
        result = type;
        if (type == PHONE_NORMAL || type == PHONE_CARPLAY || type == PHONE_BRIDGE) {
            found_v = u->v;
            found_p = u->p;
        } else
            found_aoa = u->p;
    }
    g_phone_kind = matches != 1                                            ? 0
                   : result == PHONE_CARPLAY || result == PHONE_BRIDGE ? 2
                                                                       : 1;
    return matches == 1 ? result : 0;
}

/* ---- small helpers ------------------------------------------------------------------------------------------------ */

/* 1 if the file contains token on one of its lines */
static int log_has(const char* path, const char* token)
{
    FILE* f = fopen(path, "r");
    char l[256];
    int hit = 0;
    if (!f)
        return 0;
    while (!hit && fgets(l, sizeof(l), f))
        hit = strstr(l, token) != 0;
    fclose(f);
    return hit;
}

/* USB reset of the phone through oneplus_native --reset (see oneplus_aoa.c); log of the last one in reset.log */
static void reset_phone(int bus, int device, int type, int n)
{
    char bus_text[16], device_text[16];
    char* args[] = {"./oneplus_native", "--reset", bus_text, device_text, 0};
    Child c;
    long long limit;
    snprintf(bus_text, sizeof(bus_text), "%d", bus);
    snprintf(device_text, sizeof(device_text), "%d", device);
    if (type == PHONE_ACCESSORY)
        setenv("NBT_RESET_AOA", "1", 1);
    else {
        char id[16];
        snprintf(id, sizeof(id), "%04x:%04x", found_v, found_p);
        setenv("NBT_PHONE_ID", id, 1);
        unsetenv("NBT_RESET_AOA");
    }
    if (n)
        printf("native_service: failed attempt, USB reset %d of 3 (bus %d device %d)\n", n, bus, device);
    else   /* a new connection for a setting (reconnect) */
        printf("native_service: USB reset for a new connection (bus %d device %d)\n", bus, device);
    c = spawn(args, 0, "reset.log");
    limit = ms() + 10000;
    while (alive(&c) && ms() < limit)
        usleep(100000);
    end(&c);
    unsetenv("NBT_RESET_AOA");
}

/* read and discard everything currently in a non-blocking descriptor */
static void drain(int fd)
{
    char b[65536];
    while (read(fd, b, sizeof(b)) > 0) {
    }
}

/* split a line into at most max-1 space separated tokens in place (for the optional wal.args file) */
static int split(char* s, char** v, int max)
{
    int n = 0;
    char* p = s;
    while (*p && n < max - 1) {
        while (*p == ' ')
            p++;
        if (!*p)
            break;
        v[n++] = p;
        while (*p && *p != ' ')
            p++;
        if (*p)
            *p++ = 0;
    }
    v[n] = 0;
    return n;
}

/* center800: nbt_hwvideo hides the iDrive HMI window while Android Auto is in front; make sure it is visible again after
 * nbt_hwvideo ended (also after a crash or SIGKILL of it) */
static void hmi_visible(void)
{
    int r = system("LD_LIBRARY_PATH=/opt/sys/lib:/lib:/usr/lib ./nbt_hwvideo --hmi-visible >/dev/null 2>&1");
    (void)r;
}

/* nbt_decoder outlives the service (2026-11-24): its car stream can be set up once per boot only. A second
 * nbt_decoder after a service restart got no picture: the window server kept the first stream's window (slog
 * "window 1024 ... already allocated", "buffer increment mismatch"), the car's decoder ran out of surfaces after 41
 * pictures (VideoDecode 0x80110053); without closing the stream first the head unit went down (car, unplug iPhone,
 * restart service, plug in). So the service leaves it running when it stops and the next one takes it over when its
 * arguments are the same: decoder.pid and decoder.argv in the runtime directory. */
static void argv_text(char* const* argv, const char* skip, char* out, size_t size)
{
    size_t n = 0;
    out[0] = 0;
    for (; *argv; ++argv) {
        int w;
        if (skip && !strcmp(*argv, skip))
            continue;
        w = snprintf(out + n, size - n, "%s%s", n ? " " : "", *argv);
        if (w < 0 || (size_t)w >= size - n)
            break;
        n += (size_t)w;
    }
}

/* pid is a running nbt_decoder: its command line from "pidin -p <pid> arg" (/proc/<pid>/exefile is not there on the car) */
static int is_decoder(pid_t pid)
{
    char cmd[48], line[256];
    int found = 0;
    FILE* p;
    if (pid <= 0 || kill(pid, 0) != 0)
        return 0;
    snprintf(cmd, sizeof(cmd), "pidin -p %d arg 2>/dev/null", (int)pid);
    p = popen(cmd, "r");
    if (!p)
        return 0;
    while (fgets(line, sizeof(line), p))
        if (atoi(line) == (int)pid && strstr(line, "nbt_decoder"))
            found = 1;
    pclose(p);
    return found;
}

/* at the start: the previous run's nbt_decoder taken over (same arguments) or ended (other arguments, no decoder mode) */
static void keep_decoder(Child* ndec, char** ndargv, int dmode)
{
    char want[400], want_cpu[400], had[400];
    int pid = 0;
    FILE* f = fopen("decoder.pid", "r");
    if (f) {
        if (fscanf(f, "%d", &pid) != 1)
            pid = 0;
        fclose(f);
    }
    had[0] = 0;
    f = fopen("decoder.argv", "r");
    if (f) {
        if (!fgets(had, sizeof(had), f))
            had[0] = 0;
        fclose(f);
        had[strcspn(had, "\n")] = 0;
    }
    if (is_decoder((pid_t)pid)) {
        ndec->pid = (pid_t)pid;
        ndec->adopted = 1;
        if (dmode) {   /* ndargv is set only in decoder mode */
            argv_text(ndargv, 0, want, sizeof(want));
            argv_text(ndargv, "--hw", want_cpu, sizeof(want_cpu));   /* it gave up on --hw (decoder.hwfail) */
            if (!strcmp(want, had) || !strcmp(want_cpu, had)) {
                printf("[native] nbt_decoder %d kept from the previous run\n", pid);
                return;
            }
        }
        printf("[native] nbt_decoder %d ended (%s): the picture may need a reboot\n", pid,
               dmode ? "other arguments" : "no decoder mode");
        end(ndec);
    }
    unlink("decoder.pid");
    unlink("decoder.argv");
}

/* decoder mode: nbt_decoder (started once, kept across sessions; again only if it ended), then up to 10 s until it
 * waits for a writer (http.ready). 1 = ready. */
static int decoder_ready(Child* ndec, char** ndargv, unsigned session)
{
    if (!alive(ndec)) {
        char ndecname[40];
        noted(ndec, "nbt_decoder");
        unlink("http.ready");
        if (access("decoder.hwfail", F_OK) == 0) {   /* nbt_decoder gave up on the hardware decoder */
            int k = 0, j = 0;
            for (; ndargv[k]; ++k)
                if (strcmp(ndargv[k], "--hw") != 0)
                    ndargv[j++] = ndargv[k];
            if (j != k)
                printf("[native] decoder.hwfail: nbt_decoder again without --hw\n");
            ndargv[j] = 0;
        }
        /* decoder.streamed (written by nbt_decoder with its car stream): one already had the stream in this boot, so
         * this one gets no picture until a reboot (iDrive's page asks for it: reboot=1 in the state file) */
        if (access("decoder.streamed", F_OK) == 0 && !g_reboot) {
            int fd = open("reboot.required", O_WRONLY | O_CREAT | O_TRUNC, 0644);
            if (fd >= 0)
                close(fd);
            g_reboot = 1;
            printf("[native] nbt_decoder started again: the picture needs a reboot\n");
        }
        snprintf(ndecname, sizeof(ndecname), "nbt_decoder-%u.log", session);
        setenv("LD_LIBRARY_PATH", DECODER_LIBRARY_PATH, 1);
        *ndec = spawn(ndargv, 0, ndecname);
        setenv("LD_LIBRARY_PATH", CINEMO_LIBRARY_PATH, 1);
        if (ndec->pid) {
            char text[400];
            FILE* f = fopen("decoder.pid", "w");
            if (f) {
                fprintf(f, "%d\n", (int)ndec->pid);
                fclose(f);
            }
            f = fopen("decoder.argv", "w");
            if (f) {
                argv_text(ndargv, 0, text, sizeof(text));
                fprintf(f, "%s\n", text);
                fclose(f);
            }
        }
    }
    {
        long long limit = ms() + 10000;
        while (!stopping && access("http.ready", F_OK) && alive(ndec) && ms() < limit)
            usleep(100000);
    }
    return !access("http.ready", F_OK) && alive(ndec);
}

/* hardware decoder stream shape lock (user 2026-12-08): once nbt_decoder opens a hardware H.264 stream (decoder.hwshape,
 * e.g. "1280x480" or "1280x720"), switching to a different coded resolution requires a head-unit reboot rather than
 * falling back to software decoding. 1 = compatible (or no hardware stream opened yet), 0 = mismatch. */
static int hw_shape_ok(const char* want)
{
    FILE* f = fopen("decoder.hwshape", "r");
    char have[32];
    size_t n;
    if (!f)
        return 1;
    if (!fgets(have, sizeof(have), f)) {
        fclose(f);
        return 1;
    }
    fclose(f);
    n = strlen(have);
    while (n && (have[n - 1] == '\n' || have[n - 1] == '\r'))
        have[--n] = 0;
    return !have[0] || strcmp(have, want) == 0;
}

/* ---- the car's driving side (2026-12-03, not car-tested) --------------------------------------------------------- */

/* CarPlay's dock and Android Auto's rail are on the driver's side. Decided before every session; the first one found
 * wins:
 *   NBT_DRIVE_SIDE=left|right in native_service's own environment (by hand), the package file drive-side ("left" /
 *   "right", a lasting override), DRIVE_SIDE_CAR ("left" / "right", written by whatever reads it from the car), else
 *   left with a log line.
 * CAR-INPUT(drive-side-source): where the car keeps its driving side is not known yet (vehicle order, coding, a MOST
 * or DSI property: docs/CAR_INPUTS.md), so nothing writes DRIVE_SIDE_CAR yet. The result goes to the children:
 * NBT_DRIVE_SIDE for nbt_carplay (/info rightHandDrive), NBT_DRIVER_POSITION 0 / 1 for the Android Auto core (service
 * discovery field 6, patches/nbt-aad-sdr_builder-driver-position.patch); and to DRIVE_SIDE_FILE ("left" or "right",
 * then "from=..."), where nbt_decoder places its overlays clear of the bar. */
#define DRIVE_SIDE_FILE "/fs/ram3/nbt-aa-drive-side"
#define DRIVE_SIDE_CAR "/fs/ram3/nbt-aa-drive-side-car"
#define DRIVE_SIDE_PKG "/var/opt/hmi/data/rw/NbtAndroidAutoRT/drive-side"
static int g_side_env = -1;   /* NBT_DRIVE_SIDE as native_service was started with it (read once: we set it after) */

/* 0 left, 1 right, -1 neither */
static int side_word(const char* t)
{
    if (!t)
        return -1;
    while (*t == ' ' || *t == '\t')
        ++t;
    if (!strncmp(t, "left", 4))
        return 0;
    if (!strncmp(t, "right", 5))
        return 1;
    return -1;
}

static int side_file(const char* path)
{
    char b[32];
    int side = -1;
    FILE* f = fopen(path, "r");
    if (f) {
        if (fgets(b, sizeof(b), f))
            side = side_word(b);
        fclose(f);
    }
    return side;
}

static void drive_side(void)
{
    static int last = -1;
    static const char* last_from = "";
    int side;
    const char* from;
    if (g_side_env >= 0) {
        side = g_side_env;
        from = "NBT_DRIVE_SIDE";
    } else if ((side = side_file(DRIVE_SIDE_PKG)) >= 0)
        from = "package file drive-side";
    else if ((side = side_file(DRIVE_SIDE_CAR)) >= 0)
        from = "the car";
    else {
        side = 0;
        from = "default (not known from the car)";
    }
    setenv("NBT_DRIVE_SIDE", side ? "right" : "left", 1);
    setenv("NBT_DRIVER_POSITION", side ? "1" : "0", 1);
    if (side != last || strcmp(from, last_from)) {
        FILE* f = fopen(DRIVE_SIDE_FILE ".tmp", "w");
        if (f) {
            fprintf(f, "%s\nfrom=%s\n", side ? "right" : "left", from);
            fclose(f);
            chmod(DRIVE_SIDE_FILE ".tmp", 0644);
            rename(DRIVE_SIDE_FILE ".tmp", DRIVE_SIDE_FILE);
        }
        printf("[native] driving side: %s-hand drive (%s)\n", side ? "right" : "left", from);
        last = side;
        last_from = from;
    }
}

/* ---- "Android Auto DPI" (Advanced, user 2026-12-08) ------------------------------------------------------------------ */

/* The size of the phone's interface: the density in the service discovery (NBT_VID_DPI for the core, its fields 5 and
 * 9: patches/nbt-aad-sdr_builder-pixel-aspect.patch). Decided before every Android Auto session: the package file
 * interface-dpi (the plugin's gauge, 100 .. 200), else the DPI boot.sh started native_service with (150, 140 in the
 * classic picture mode, or mode.dpi / vid.dpi). The phone takes it only when it connects, so a change during an Android
 * Auto session comes with RECONNECT_FILE (the plugin): the session ends and the phone connects again (see main). CarPlay
 * takes no DPI (user 2026-12-08: Android Auto only). */
#define DPI_PKG "/var/opt/hmi/data/rw/NbtAndroidAutoRT/interface-dpi"
#define RECONNECT_FILE "/fs/ram3/nbt-aa-reconnect"
static char g_dpi_env[16];   /* NBT_VID_DPI as native_service was started with it (read once: we set it after) */

static void interface_dpi(void)
{
    static char last[16];
    char b[32];
    int dpi = 0;
    FILE* f = fopen(DPI_PKG, "r");
    if (f) {
        if (fgets(b, sizeof(b), f))
            dpi = atoi(b);
        fclose(f);
    }
    if (dpi >= 60 && dpi <= 400)
        snprintf(b, sizeof(b), "%d", dpi);
    else {
        dpi = 0;
        snprintf(b, sizeof(b), "%s", g_dpi_env);
    }
    if (b[0])
        setenv("NBT_VID_DPI", b, 1);
    else
        unsetenv("NBT_VID_DPI");
    if (strcmp(b, last)) {
        printf("[native] Android Auto DPI: %s (%s)\n", b[0] ? b : "the core's default",
               dpi ? "package file interface-dpi" : "as native_service was started");
        snprintf(last, sizeof(last), "%s", b);
    }
}

/* ---- main ------------------------------------------------------------------------------------------------------------ */

int main(int argc, char** argv)
{
    Child lease = {0, 0, 0, 0};   /* accessory_window: keeps the stock USB stack from claiming the phone */
    Child http = {0, 0, 0, 0};    /* fifo_http (or nbt_live_file in the old shadow mode) */
    Child decoder = {0, 0, 0, 0}; /* decode_runner -> NmeCmdLine */
    Child frames = {0, 0, 0, 0};  /* old modes only: native_frames (PNG) or nbt_wal_present */
    Child capture = {0, 0, 0, 0}; /* oneplus_native --capture-video: the Android Auto session */
    Child knob = {0, 0, 0, 0};    /* nbt_knob: iDrive controller -> input.fifo */
    Child hwv = {0, 0, 0, 0};     /* nbt_hwvideo: shows the video window in front of iDrive */
    Child ndec = {0, 0, 0, 0};    /* decoder mode: nbt_decoder, started once and kept across sessions */
    Child carplay = {0, 0, 0, 0}; /* CarPlay mode: nbt_carplay, one per iPhone session */
    int carplay_failures = 0;
    int kept = 0; /* nbt_decoder left running for the next service run */
    int sess_bus = -1, sess_device = -1; /* the accessory-mode device of the last Android Auto session */
    int reconnect = 0; /* the session ended for a new DPI (RECONNECT_FILE): the phone again, not a failed attempt */
    (void)argv;
    int guard = -1, lock = -1, bus, device, type, attempts = 0, resets = 0;
    long long absent_since = 0, capture_began = 0;
    int live = 0, wal = 0, gate = 0, hw = 0, res720 = 0, center = 0, ana = 0, right = 0, dmode = 0; /* mode switches */
    int dmode_sharp = 1, dmode_want60 = 1, dmode_cp480 = 0; /* decoder mode stream shape shared by Android Auto and CarPlay */
    unsigned session = 0;
    char bus_text[16], device_text[16], shadow[200], walargs[160], *wargv[16], ndecargs[160], *ndargv[24];

    if (argc != 1 || geteuid() != 0 || chdir(RUNTIME_DIR))
        return 2;
    setvbuf(stdout, 0, _IOLBF, 0);   /* native.log (boot.sh): each line as it happens */
    g_log_dir = getenv("NBT_AA_LOG_DIR");
    if (g_log_dir && !g_log_dir[0])
        g_log_dir = 0;
    {
        const char* version = getenv("NBT_AA_VERSION");
        const char* slot = getenv("NBT_AA_SLOT");
        time_t now = time(0);
        char date[32] = "";
        strftime(date, sizeof(date), "%Y-%m-%d %H:%M:%S", gmtime(&now));
        printf("=== native.log %s UTC, version %s (%s)\n[native] session logs: %s%s\n", date,
               version ? version : "unknown", slot ? slot : "no slot", g_log_dir ? g_log_dir : "in RAM",
               g_log_dir ? " (persistent logging)" : "");
    }
    signal(SIGTERM, stopped);
    signal(SIGINT, stopped);
    signal(SIGPIPE, SIG_IGN);
    /* one instance only */
    lock = open("service.lock", O_WRONLY | O_CREAT | O_EXCL, 0600);
    if (lock < 0)
        return 2;
    close(lock);
    own_log_appends();
    journal("service start pid=%d", (int)getpid());
    /* annexb.fifo stays while a kept nbt_decoder waits on it */
    if ((mkfifo("annexb.fifo", 0600) && errno != EEXIST) || (mkfifo("raw.fifo", 0600) && errno != EEXIST))
        goto done;
    /* keep a reader on raw.fifo open so a writer (shared Cinemo service in the old PNG mode) never gets SIGPIPE */
    guard = open("raw.fifo", O_RDONLY | O_NONBLOCK);
    if (guard < 0)
        goto done;
    fcntl(guard, F_SETFD, FD_CLOEXEC);

    /* ---- environment for oneplus_native and the NBT-AAD core (read by the children) ---- */
    setenv("LD_LIBRARY_PATH", CINEMO_LIBRARY_PATH, 1);
    setenv("NBT_AA_TLS_CERT", RUNTIME_DIR "/cert.pem", 1);
    setenv("NBT_AA_TLS_KEY", RUNTIME_DIR "/key.pem", 1);
    setenv("NBT_AA_TLS_CA", RUNTIME_DIR "/ca.pem", 1);
    /* Any phone: the phone's certificate must chain to ca.pem = Google Automotive Link root (valid until 2044), the root
     * behind every Android Auto phone; validity and key usage are still checked. No per-app leaf pin any more (the OnePlus
     * leaf sha256:893145f5... would break with another phone or an Android Auto app update). peer.pin restores a pin. */
    setenv("NBT_AA_TLS_PEER", "chain", 1);
    {
        FILE* f = fopen("peer.pin", "r");
        char pin[80];
        if (f) {
            if (fgets(pin, sizeof(pin), f)) {
                size_t n = strlen(pin);
                while (n && (pin[n - 1] == '\n' || pin[n - 1] == '\r'))
                    pin[--n] = 0;
                if (n == 71 && !strncmp(pin, "sha256:", 7)) /* "sha256:" + 64 hex digits */
                    setenv("NBT_AA_TLS_PEER", pin, 1);
            }
            fclose(f);
        }
    }
    setenv("NBT_AA_CAPTURE_PREFIX", RUNTIME_DIR "/session", 1);
    setenv("NBT_AA_LIVE_FIFO", RUNTIME_DIR "/annexb.fifo", 1);
    /* identity the head unit reports to the phone in the service discovery response */
    setenv("NBT_SDR_IDENTITY", "1", 1);
    setenv("NBT_CAR_MAKE", "BMW", 1);
    setenv("NBT_CAR_MODEL", "F07", 1);
    /* Phone canvas 800x480 (NBT_VID_RES=1 in capture). The reference default insets 0,240,0,0 are meant for a 1280x720 canvas
     * and left the phone only the top 240 rows (vehicle 2026-11-06: picture in the upper half only). 0,180,0,0 leaves
     * 800x300 = the 8:3 shape of the 1280x480 display, stretched 1.6x both ways. Not overwritten when the caller sets it. */
    setenv("NBT_VID_INSETS", "0,180,0,0", 0);
    /* pad each H.264 access unit to 8 KB with a filler NAL so the decoder's byte buffers fill quickly (input lag) */
    setenv("NBT_AA_PAD", "8192", 0);
    setenv("NBT_CAR_YEAR", "2014", 1);
    setenv("NBT_HU_MODEL", "HU_NBT", 1);
    g_side_env = side_word(getenv("NBT_DRIVE_SIDE"));
    drive_side();
    snprintf(g_dpi_env, sizeof(g_dpi_env), "%s", getenv("NBT_VID_DPI") ? getenv("NBT_VID_DPI") : "");
    /* Android Auto sound in the car (2026-11-18, aa_media_out.hpp): the media channel (9) is offered to the phone, its
     * sound goes into io-amp input input_multich_0, which plays as main source f3, iDrive's Online Entertainment 1
     * (since 2026-12-06, user, OrpheeGT's finding: 8 channels at 44.1 kHz; f6 with input_stereo_1 until then, which cars
     * with rear-seat screens refuse, GitHub issue #73; the car accepted f3 on 2026-11-18). The same for CarPlay
     * (nbt_carplay). nbt_knob treats f3 as the Android Auto audio source (play / NAV in Android Auto switch to it,
     * leaving it pauses the phone) and leaves iDrive's AUX alone; choosing it in iDrive (cars with Online Entertainment
     * coded have its row in Multimedia) brings the picture up (NBT_AUX_OPENS_AA). The file media-jack in
     * the runtime directory brings back the cable setup: no media channel (the phone plays on its own jack), the
     * Android Auto source is AUX (bb) and choosing AUX opens Android Auto, as before. */
    if (access("media-jack", F_OK) != 0) {
        setenv("NBT_SDR_DROP", "2,4", 1); /* services not offered to the phone (see NBT-AAD sdr_builder) */
        setenv("NBT_AA_MEDIA_OUT", "input_multich_0", 0);
        /* keep channel 8 a GUIDANCE sink (car 2026-11-18: the NBT-AAD SDR builder retypes it to SYSTEM_AUDIO in its
         * Bluetooth audio mode, "nav prompts over Bluetooth"; without Bluetooth audio the phone then spoke the
         * navigation prompts on its own speaker) */
        setenv("NBT_GUIDANCE_BT", "0", 1);
        /* prompts while another source plays: input_stereo_3 over connection b8 (nbt_knob builds it); file prompts-off
         * = only on Android Auto's own source */
        if (access("prompts-off", F_OK) != 0) setenv("NBT_AA_PROMPT_OUT", "input_stereo_3", 0);
        else { unsetenv("NBT_AA_PROMPT_OUT"); setenv("NBT_PROMPT_CONN", "0", 1); }
        setenv("NBT_AUX_SOURCE", "f3", 0);
        setenv("NBT_AUX_OPENS_AA", "1", 0);
    } else {
        setenv("NBT_SDR_DROP", "2,4,9", 1);
        unsetenv("NBT_AA_MEDIA_OUT");
        unsetenv("NBT_AA_PROMPT_OUT");
    }
    /* 15 s of silence before the session counts as dead (was 5; car 2026-11-17 and 2026-11-19: sessions ended after 5 s
     * without anything from the phone, while it had not crashed and its USB link stayed up). The phone pings once a
     * second, so silence is never normal; a short stall now freezes the picture instead of ending the session. A real
     * unplug still ends it at once (the USB transfer fails). */
    setenv("NBT_RX_TIMEOUT_S", "15", 1);

    /* ---- mode switches (files in the runtime directory) ---- */
    /* Old experimental mode: if shadow.path names a file under /fs/usb0/, nbt_live_file shadows that file with the live
     * H.264 stream so the STOCK USB video player plays it (experiments/usb-file-overlay). In that mode fifo_http,
     * native_frames and decode_runner are not started. Without shadow.path nothing changes. */
    shadow[0] = 0;
    {
        FILE* f = fopen("shadow.path", "r");
        if (f) {
            if (fgets(shadow, sizeof(shadow), f)) {
                size_t n = strlen(shadow);
                while (n && (shadow[n - 1] == '\n' || shadow[n - 1] == '\r' || shadow[n - 1] == ' '))
                    shadow[--n] = 0;
                if ((strncmp(shadow, "/fs/usb0/", 9) && strncmp(shadow, "/fs/pfs0/", 9)) || n <= 9)
                    shadow[0] = 0;
            }
            fclose(f);
        }
    }
    live = shadow[0] != 0;
    /* Old experimental mode: if wal.args exists, nbt_wal_present (decoded picture as a WAL sprite in front of the HMI,
     * arguments from that file, may be empty) replaces native_frames (experiments/wal-overlay; crashed the car). */
    walargs[0] = 0;
    {
        FILE* f = fopen("wal.args", "r");
        if (f) {
            wal = 1;
            if (fgets(walargs, sizeof(walargs), f)) {
                size_t n = strlen(walargs);
                while (n && (walargs[n - 1] == '\n' || walargs[n - 1] == '\r'))
                    walargs[--n] = 0;
            }
            fclose(f);
        }
    }
    if (wal) {
        wargv[0] = "./nbt_wal_present";
        split(walargs, wargv + 1, 15);
    }
    gate = access("gate.mode", F_OK) == 0;
    /* Hardware video mode (hw.mode, car-proven path 2026-11-07): the decoder renders into the stock video window
     * (decode_runner "screen"), nbt_hwvideo asks VideoApp for the video connection and shows it in front of iDrive.
     * No YUV FIFO, no RGBA conversion, no WAL sprites. Takes precedence over wal.args. */
    hw = access("hw.mode", F_OK) == 0 && access("nbt_hwvideo", X_OK) == 0;
    /* res720 (hardware mode only): the phone sends 1280x720 and draws into rows 0..479 (1280x480, the display shape);
     * the decoder crops these rows. Sharper vertically than 800x300; the capture stays 800x480. */
    res720 = hw && access("res720", F_OK) == 0;
    if (res720) {
        setenv("NBT_VID_RES", "2", 1);
        setenv("NBT_VID_INSETS", "0,240,0,0", 1);
    }
    /* center800 (hardware mode only, wins over res720; user request 2026-11-08): the phone draws the whole 800x480 canvas,
     * shown 1:1 in the middle of the 1280x480 display (black bars of 240 px left and right). No scaling at all: as sharp as
     * the video path allows (the capture is 800x480 anyway), instead of 800x300 stretched 1.6x both ways. */
    center = hw && access("center800", F_OK) == 0;
    /* split800 (user idea 2026-11-08): same 1:1 picture at the LEFT edge (0..799); iDrive stays visible on the right
     * 480 px, exactly where its own split screen (480x480 windows) sits. This is the "16:9" mode of the HMI page. */
    right = hw && !center && access("split800", F_OK) == 0;
    if (right)
        center = 1;
    if (center) {
        res720 = 0;
        setenv("NBT_VID_RES", "1", 1);
        setenv("NBT_VID_INSETS", "0,0,0,0", 1);
    }
    /* anamorph (hardware mode only, user idea 2026-11-08): the phone is told that the pixels are 1.6x wider than tall
     * (VideoConfig pixel_aspect_ratio_e4 = 16000) and draws its whole 800x480 canvas squeezed horizontally; the GPU
     * stretches 800 -> 1280 only horizontally, so the picture fills the display with 480 instead of 300 rows.
     * This is the "wide" mode of the HMI page. */
    ana = hw && !center && access("anamorph", F_OK) == 0;
    if (ana) {
        res720 = 0;
        setenv("NBT_VID_RES", "1", 1);
        setenv("NBT_VID_INSETS", "0,0,0,0", 1);
        setenv("NBT_VID_PAR", "16000", 0);
    }
    /* decoder mode (optional, 2026-11-18): the picture is decoded and shown by nbt_decoder (src/android_auto/decoder:
     * FFmpeg H.264 on the CPU, shown through the car's INvVideo in iDrive's EARLYVIDEO window). Replaces fifo_http +
     * Cinemo (decode_runner) + nbt_hwvideo for each session; the window hides itself while /fs/ram3/nbt-aa-hidden
     * exists. Whole 800x480 canvas: full width (anamorph, stretched to 1280x480) or, with split800, 1:1 in an 800x480
     * window (--size 800x480) so iDrive's split screen stays visible on the right. center800 is not offered here.
     * decoder.60fps: ask the phone for 60 fps (NBT_VID_FPS) and configure the car's stream for 60 (--fps 60). decoder.args: extra
     * arguments for nbt_decoder (one line, after ours). */
    dmode = hw && access("decoder.mode", F_OK) == 0 && access("nbt_decoder", X_OK) == 0;
    /* NBT_AA_BG_FOCUS=1 (decoder mode, user 2026-11-25): while the page is not on screen no video is decoded. Android
     * Auto: the phone gets video focus NATIVE and pauses its video (aa_video_capture.cpp); CarPlay: nbt_carplay drops
     * the frames (cp_screen.c). Back on screen both send a fresh key frame. decoder.bgvideo = keep decoding, as before. */
    if (dmode && access("decoder.bgvideo", F_OK) != 0)
        setenv("NBT_AA_BG_FOCUS", "1", 1);
    else
        unsetenv("NBT_AA_BG_FOCUS");
    if (dmode) {
        int n = 0;
        const int gsplit = right;
        const int want60 = access("decoder.60fps", F_OK) == 0;
        /* decoder.720 (full screen, default since 2026-11-23: nbt-aa-boot.sh writes it unless $P/decoder.800): the phone draws a 1280x720 canvas with its interface in the top
         * 480 rows (inset 0,240,0,0, as NBT-AAD's own default for this panel) and nbt_decoder shows those rows 1:1:
         * sharp, instead of 800x480 stretched 1.6x horizontally. 2.4x the pixels to decode on the CPU. */
        const int sharp = !gsplit && access("decoder.720", F_OK) == 0;
        dmode_sharp = sharp;
        dmode_want60 = want60;
        dmode_cp480 = sharp && access("carplay.480", F_OK) == 0;
        if (dmode_cp480)
            printf("[native] CarPlay legacy 480p video enabled (carplay.480)\n");
        center = right = res720 = 0;
        ana = !gsplit && !sharp;
        setenv("NBT_VID_RES", sharp ? "2" : "1", 1);
        setenv("NBT_VID_INSETS", sharp ? "0,240,0,0" : "0,0,0,0", 1);
        if (gsplit || sharp)
            unsetenv("NBT_VID_PAR");
        else
            setenv("NBT_VID_PAR", "16000", 0);
        if (want60)
            setenv("NBT_VID_FPS", "60", 1);
        ndargv[n++] = "./nbt_decoder";
        ndargv[n++] = "--input";
        ndargv[n++] = "annexb.fifo";
        ndargv[n++] = "--ready";
        ndargv[n++] = "http.ready";
        if (gsplit) {
            ndargv[n++] = "--size";
            ndargv[n++] = "800x480";
        }
        if (sharp) {
            ndargv[n++] = "--rows";
            ndargv[n++] = "480";
        }
        /* decoder.hw (test 2026-11-22): the car's own hardware H.264 decoder; decoder.hwfail (written by nbt_decoder
         * when it gave up on it) turns it off until the next boot */
        if (access("decoder.hw", F_OK) == 0) {
            if (access("decoder.hwfail", F_OK) == 0)
                printf("[native] decoder.hw: off until the next boot (decoder.hwfail)\n");
            else
                ndargv[n++] = "--hw";
        }
        if (want60) {
            ndargv[n++] = "--fps";
            ndargv[n++] = "60";
        }
        ndargv[n] = 0;
        {
            FILE* f = fopen("decoder.args", "r");
            if (f) {
                if (fgets(ndecargs, sizeof(ndecargs), f)) {
                    size_t k = strlen(ndecargs);
                    while (k && (ndecargs[k - 1] == '\n' || ndecargs[k - 1] == '\r'))
                        ndecargs[--k] = 0;
                    split(ndecargs, ndargv + n, 24 - n);
                }
                fclose(f);
            }
        }
    }

    keep_decoder(&ndec, ndargv, dmode);
    g_reboot = access("reboot.required", F_OK) == 0;   /* RAM: until the next boot */

    g_carplay = dmode && access("nbt_carplay", X_OK) == 0 && access("carplay.off", F_OK) != 0;
    if (g_carplay)
        printf("[native] CarPlay mode: an iPhone starts nbt_carplay\n");
    journal("mode decoder=%d carplay=%d", dmode, g_carplay);

    /* ---- processes that run for the whole service life ---- */
    if (live) {
        char* args[] = {"./nbt_live_file", "--path", shadow, "--fifo", "annexb.fifo", "--ready", "http.ready",
                        "--seconds", "0", 0};
        unlink("http.ready");
        http = spawn(args, 0, "live_file.log");
        {
            long long limit = ms() + 5000;
            while (!stopping && access("http.ready", F_OK) && alive(&http) && ms() < limit)
                usleep(100000);
        }
        if (access("http.ready", F_OK) || !alive(&http))
            goto done;
    }
    {
        char* args[] = {"./accessory_window", "--owned-window", 0};
        lease = spawn(args, 0, "window.log");
    }
    usleep(500000);
    if (!alive(&lease))
        goto done;
    /* Optional iDrive controller (nbt_knob present): observe-only MOST client, writes key lines into input.fifo, which the
     * live AA session (oneplus_native --capture-video) reads. Runs for the whole service life, independent of sessions.
     * nbt_knob needs /opt/sys/lib (libsys_dsi_colibry.so.3 and its dependencies; car 2026-11-07: "Library cannot be found"
     * with the Cinemo library path), so it gets its own library path for the fork. */
    unlink("/fs/ram3/nbt-aa-bt-off");   /* no CarPlay session yet (see nbt_knob's Bluetooth audio) */
    unlink("/fs/ram3/nbt-aa-phonecall");   /* no call on the iPhone yet (cp_iap2.c, nbt_knob) */
    if (!access("nbt_knob", X_OK) && (!mkfifo("input.fifo", 0600) || errno == EEXIST)) {
        char* args[] = {"./nbt_knob", 0};
        /* steering-wheel voice button: a long press starts the Google Assistant while Android Auto is on screen (the
         * car's microphone goes to the phone, aa_mic); a short press stays with BMW's voice control.
         * NBT_PTT_ASSISTANT=0 leaves the long press to iDrive too. */
        setenv("NBT_PTT_ASSISTANT", "1", 0);
        setenv("LD_LIBRARY_PATH", SYSTEM_LIBRARY_PATH, 1);
        knob = spawn(args, 0, "knob.log");
        setenv("LD_LIBRARY_PATH", CINEMO_LIBRARY_PATH, 1);
    }

    /* decoder mode at boot (car 2026-11-18): with the phone already plugged in, nbt_decoder started ~19 s after boot
     * (our plugin starts the service as soon as iDrive loads it) showed its first pictures from 23 s on, and from
     * ~26 s every upload waited 3 s (VideoFrame 0x800f0053) for good. At 26 s iDrive logs "MARKER HMIReady" and its
     * navigation guidance viewer attaches its views; started after that (phone plugged in later) it works. So right
     * after boot the phone is not touched until "MARKER HMIReady" is in the system log, plus decoder.delay seconds
     * (default 2). Later starts (mode change, service restart) do not wait: after 90 s of uptime the check is
     * skipped, and the wait ends at 60 s of uptime at the latest. */
    if (dmode && ms() < 90000) {
        long grace = 2;
        FILE* f = fopen("decoder.delay", "r");
        if (f) {
            long v;
            if (fscanf(f, "%ld", &v) == 1 && v >= 0 && v <= 60)
                grace = v;
            fclose(f);
        }
        while (!stopping && ms() < 60000 && system("sloginfo 2>/dev/null | grep -q 'MARKER HMIReady'") != 0) {
            report("waiting_for_hmi", session);
            usleep(500000);
        }
        {
            long long until = ms() + grace * 1000;
            while (!stopping && ms() < until)
                usleep(100000);
        }
    }

    /* ---- one Android Auto session per loop pass ---- */
    while (!stopping && alive(&lease)) {
        /* Optional HMI gate (file gate.mode in the runtime directory): the phone is only touched after the Android Auto
         * page in the HMI was opened, which creates /fs/ram3/nbt-aa-request (see src/idrive/aa_entry_plugin.cpp). */
        if ((gate || access(GATE_FILE, F_OK) == 0) && access(HMI_REQUEST_FILE, F_OK)) {
            find_phone(&bus, &device);
            report("waiting_for_hmi", session);
            sleep(1);
            continue;
        }
        type = find_phone(&bus, &device);
        if (!type) {
            attempts = 0;
            /* gone for more than 10 s: really unplugged (a USB reset of ours only makes it vanish for a moment) */
            if (!absent_since)
                absent_since = ms();
            if (ms() - absent_since > 10000) {
                resets = 0;
                /* manual connection: the press on "Use ..." was for that phone; the next one waits for another */
                if (access(GATE_FILE, F_OK) == 0 && unlink(HMI_REQUEST_FILE) == 0)
                    printf("[native] phone gone: the HMI request is used up\n");
            }
            report(g_phone_present ? "several_devices" : "waiting_for_phone", session);
            sleep(1);
            continue;
        }
        absent_since = 0;
        /* An iPhone (CarPlay mode): nbt_carplay does everything itself (USB configuration, pairing, iAP2, AirPlay)
         * and writes the picture into annexb.fifo for nbt_decoder, as oneplus_native does; it ends when the iPhone is
         * unplugged or the session fails. Three short runs in a row: the iPhone is left alone until it is unplugged. */
        if (type == PHONE_CARPLAY || type == PHONE_BRIDGE) {
            const char* want = !dmode_sharp ? "800x480" : dmode_cp480 ? "1280x480" : "1280x720";
            char* args[8];
            int na = 0;
            char cpname[40];
            long long began, ran;
            const char* kind = type == PHONE_BRIDGE ? "carplay-wireless" : "carplay";   /* for the journal */
            if (dmode && !hw_shape_ok(want)) {
                if (strcmp(g_last_state, "switch_reboot") != 0) {
                    printf("[native] CarPlay wants %s but hardware decoder is locked to another mode: reboot required\n",
                           want);
                    step("Reboot head unit to switch mode");
                }
                report("switch_reboot", session);
                sleep(1);
                continue;
            }
            ++session;
            report("starting_decoder", session);
            journal("session %u start kind=%s bus=%d dev=%d", session, kind, bus, device);
            old_logs(session);
            step(type == PHONE_BRIDGE ? "Wireless: starting the picture decoder"
                                      : "iPhone found: starting the picture decoder");
            if (!decoder_ready(&ndec, ndargv, session)) {
                journal("session %u end kind=%s not started: nbt_decoder not ready", session, kind);
                report("connecting", session);
                sleep(2);
                continue;
            }
            snprintf(cpname, sizeof(cpname), "carplay-%u.log", session);
            args[na++] = "./nbt_carplay";
            if (type == PHONE_BRIDGE)   /* waits for iPhones over the board, one session per run */
                args[na++] = "--wireless";
            if (!dmode_sharp) {   /* split800 / decoder.800: match Android Auto's 800x480 stream */
                args[na++] = "--size";
                args[na++] = "800x480";
            } else if (dmode_cp480) {   /* legacy 480p CarPlay (carplay.480) */
                args[na++] = "--size";
                args[na++] = "1280x480";
            }
            if (!dmode_want60) {
                args[na++] = "--fps";
                args[na++] = "30";
            }
            args[na] = 0;
            unlink("/fs/ram3/nbt-aa-media");
            unlink("/fs/ram3/nbt-aa-nowplaying");   /* an Android Auto session's title (nbt_knob's track list) */
            drive_side();
            setenv("LD_LIBRARY_PATH", SYSTEM_LIBRARY_PATH, 1);
            step(type == PHONE_BRIDGE ? "Wireless: starting CarPlay" : "CarPlay: starting");   /* nbt_carplay goes on */
            carplay = spawn(args, 0, cpname);
            setenv("LD_LIBRARY_PATH", CINEMO_LIBRARY_PATH, 1);
            report("running", session);
            began = ms();
            while (!stopping && alive(&carplay) && alive(&ndec)) {
                usleep(200000);
                keep_reported(session);
            }
            report("draining", session);
            end(&carplay);
            unlink("/fs/ram3/nbt-aa-bt-off");   /* nbt_knob: the NBT's Bluetooth audio for this iPhone back on */
            unlink("/fs/ram3/nbt-aa-phonecall");
            /* the run's length, taken where it was before the journal existed: what the journal's reads and writes
             * below take must not turn an early run into a good one */
            ran = ms() - began;
            session_end_noted(session, kind, ran, &carplay, cpname);
            noted(&ndec, "nbt_decoder");   /* if it ended under the session */
            if (type == PHONE_BRIDGE) {
                if (!stopping)
                    sleep(2);
                continue;
            }
            /* diagnostic: every run's length and what the count below does with it (a run under 60 s counts as early
             * whatever ended it) */
            printf("[native] nbt_carplay session %u ended after %lld ms (early runs so far: %d)\n", session,
                   ran, ran >= 60000 ? 0 : carplay_failures + 1);
            if (ran >= 60000)
                carplay_failures = 0;
            else if (++carplay_failures >= 3) {
                printf("[native] nbt_carplay ended early 3 times: the iPhone is left alone until it is unplugged\n");
                if (find_phone(&bus, &device) == PHONE_CARPLAY) {   /* its address after the CarPlay re-connect */
                    ignore_dev(bus, device, found_v, found_p);
                    printf("[native] left alone: the device at bus %d address %d\n", bus, device);
                    journal("iphone left alone until unplugged: 3 early runs, bus=%d dev=%d", bus, device);
                }
                else {
                    printf("[native] not left alone: no single iPhone found just now\n");
                    journal("iphone not left alone after 3 early runs: no single iPhone found just now");
                }
                carplay_failures = 0;
            }
            if (!stopping)
                sleep(2);
            continue;
        }
        /* The last attempt failed (user 2026-11-12: after "Restart Android Auto" the phone often did not come back until
         * it was replugged): reset its USB port, the software version of pulling the cable, and try again. "Reconnect the
         * phone" only after 3 resets in a row; a real unplug (> 10 s) or a good session starts the count again. */
        if (attempts > 0) {
            if (resets >= 3) {
                report("replug_required", session);
                sleep(2);
                continue;
            }
            ++resets;
            report("connecting", session);
            reset_phone(bus, device, type, resets);
            attempts = 0;
            sleep(3);
            continue;
        }

        /* step 2: switch a normal-mode phone to accessory mode; it then reappears as 18d1:2d00/2d01 */
        if (type == PHONE_NORMAL) {
            Child sw;
            char* args[] = {"./oneplus_native", "--switch-aa", bus_text, device_text, 0};
            char id[16];
            report("connecting", session);
            step("Android phone found: switching to Android Auto");
            snprintf(id, sizeof(id), "%04x:%04x", found_v, found_p);
            setenv("NBT_PHONE_ID", id, 1);
            snprintf(bus_text, sizeof(bus_text), "%d", bus);
            snprintf(device_text, sizeof(device_text), "%d", device);
            sw = spawn(args, 0, "switch.log");
            while (!stopping && alive(&sw))
                usleep(100000);
            end(&sw);
            if (stopping)
                break;
            /* no AOA answer at all: not an Android phone (USB stick, other device): leave it alone until it is unplugged */
            if (!log_has("switch.log", "AOA_PROTOCOL_OK")) {
                ignore_dev(bus, device, found_v, found_p);
                report("unsupported_device", session);
                sleep(1);
                continue;
            }
            sleep(1);
            if (find_phone(&bus, &device) != PHONE_ACCESSORY) {
                ++attempts;
                continue;
            }
        }

        /* step 3: the video chain for this session */
        {
            const char* want = dmode_sharp ? "1280x720" : "800x480";
            if (dmode && !hw_shape_ok(want)) {
                if (strcmp(g_last_state, "switch_reboot") != 0) {
                    printf("[native] Android Auto wants %s but hardware decoder is locked to another mode: reboot required\n",
                           want);
                    step("Reboot head unit to switch mode");
                }
                report("switch_reboot", session);
                sleep(1);
                continue;
            }
        }
        report("connecting", session);
        ++attempts;
        ++session;
        sess_bus = bus;
        sess_device = device;
        report("starting_decoder", session);
        journal("session %u start kind=android bus=%d dev=%d", session, bus, device);
        old_logs(session);
        step("Android Auto: starting the picture decoder");
        drain(guard);
        /* no leftover client of the shared io-nme from an earlier, abruptly ended session (only our own NmeCmdLine copy
         * exists: the stock player works through mme/io-media-cinemo, never NmeCmdLine) */
        if (hw) {
            int r = system("slay -f -Q -s TERM NmeCmdLine >/dev/null 2>&1");
            (void)r;
            usleep(500000);
            r = system("slay -f -Q -s KILL NmeCmdLine >/dev/null 2>&1");
            (void)r;
        }
        if (found_aoa == AOA_PRODUCT_ACCESSORY_ADB)
            setenv("NBT_AOA_PRODUCT", "2d01", 1);
        else
            unsetenv("NBT_AOA_PRODUCT");
        if (dmode) {
            /* nbt_decoder reads the FIFO itself and creates http.ready when it waits for a writer. It is started once
             * and kept for the following sessions (a closed FIFO only ends that session's stream): car
             * 2026-11-18/19, starting and killing it for every session froze the whole iDrive display when the phone
             * was plugged in again (once "NO SIGNAL" and an iDrive restart). Started again only if it ended. */
            decoder_ready(&ndec, ndargv, session);
        } else if (!live) {
            unlink("http.ready");
            {
                char* args[] = {"./fifo_http", "annexb.fifo", "http.ready", 0};
                http = spawn(args, 0, 0);
            }
            if (hw) {
                /* hardware mode: nothing between decoder and screen */
            } else if (wal)
                frames = spawn(wargv, "raw.fifo", "present.log");
            else {
                char* args[] = {"./native_frames", "--seconds", "0", "--fps", "3", 0};
                frames = spawn(args, "raw.fifo", "frames.log");
            }
            {
                char* args[] = {"./decode_runner", "0", RUNTIME_DIR "/NmeCmdLine", "http://127.0.0.1:18765/live.h264",
                                hw ? ((center || ana) ? "screencenter" : res720 ? "screen720" : "screen")
                                   : RUNTIME_DIR "/raw.fifo",
                                0};
                char decname[40];
                snprintf(decname, sizeof(decname), "decoder-%u.log", session);
                decoder = spawn(args, 0, decname);
            }
            /* wait up to 10 s until the player is connected to fifo_http */
            {
                long long limit = ms() + 10000;
                while (!stopping && access("http.ready", F_OK) && alive(&http) && alive(&decoder) && ms() < limit)
                    usleep(100000);
            }
            /* the decoder already crops to the content rows (-vr), so the window is the plain 800x480 output;
             * viewport x,y,w,h on the 1280x480 display: centred (240,0) or left edge (0,0, iDrive stays visible) */
            if (hw && !stopping) {
                char* args[] = {"./nbt_hwvideo", "--rows", "480", center ? "--viewport" : 0,
                                right ? "0,0,800,480" : "240,0,800,480", right ? "--keep-hmi" : 0, 0};
                char hwname[40];
                snprintf(hwname, sizeof(hwname), "hwvideo-%u.log", session);
                setenv("LD_LIBRARY_PATH", SYSTEM_LIBRARY_PATH, 1);
                hwv = spawn(args, 0, hwname);
                setenv("LD_LIBRARY_PATH", CINEMO_LIBRARY_PATH, 1);
            }
        }

        /* step 4: the Android Auto session itself (old live mode: nbt_live_file, kept in 'http', runs all the time) */
        if (!stopping && (dmode ? (!access("http.ready", F_OK) && alive(&ndec))
                              : live ? alive(&http) : (!access("http.ready", F_OK) && alive(&decoder) && alive(&http)))) {
            char* args[] = {"./oneplus_native", "--capture-video", bus_text, device_text, 0};
            snprintf(bus_text, sizeof(bus_text), "%d", bus);
            snprintf(device_text, sizeof(device_text), "%d", device);
            {
                char capname[40];
                snprintf(capname, sizeof(capname), "capture-%u.log", session);
                unlink("/fs/ram3/nbt-aa-media"); /* the phone's media state, written anew by this session */
                unlink("/fs/ram3/nbt-aa-nowplaying"); /* its title, likewise (patches/nbt-aad-aa_session-media-title) */
                unlink(RECONNECT_FILE);   /* first: a change after this goes with a new request */
                interface_dpi();
                drive_side();
                step("Android Auto: connecting");   /* oneplus_native goes on (aa_video_capture.cpp, the core) */
                capture = spawn(args, 0, capname);
                capture_began = ms();
            }
            report("running", session);
            {
                long long began = ms();
                reconnect = 0;
                while (!stopping && alive(&capture) && (dmode ? alive(&ndec) : alive(&http)) &&
                       (live || dmode || (alive(&decoder) && (hw || alive(&frames))))) {
                    usleep(200000);
                    keep_reported(session);
                    if (access(RECONNECT_FILE, F_OK) == 0) {
                        unlink(RECONNECT_FILE);
                        reconnect = 1;
                        printf("[native] a new DPI for session %u: it ends, the phone connects again\n", session);
                        break;
                    }
                }
                /* a session that ran for a minute was a good one: its end is not a failed attempt (review 2026-11-09:
                 * the counter was only reset by unplugging, so the third normal session end of a drive showed
                 * "replug the phone") */
                if (ms() - began >= 60000)
                    attempts = resets = 0;
            }
        }

        /* step 5: tear the chain down (video window first, so iDrive is visible again) */
        report("draining", session);
        end(&hwv);
        if (center)
            hmi_visible();
        end(&capture);
        if (!live)
            end(&http);
        {
            long long limit = ms() + 3000;
            while (alive(&decoder) && ms() < limit)
                usleep(20000);
        }
        end(&decoder);
        {
            long long limit = ms() + 2000;
            while (alive(&frames) && ms() < limit)
                usleep(20000);
        }
        end(&frames);
        drain(guard);
        if (!live && !dmode)
            unlink("http.ready");
        /* Clear only the FIFO bytes left by this completed session (live mode: nbt_live_file owns the FIFO reader;
         * decoder mode: nbt_decoder keeps reading it). */
        if (!live && !dmode) {
            int fd = open("annexb.fifo", O_RDONLY | O_NONBLOCK);
            if (fd >= 0) {
                drain(fd);
                close(fd);
            }
        }
        /* journal, once the chain is down: the session's program, then every other program that ended with it */
        session_end_noted(session, "android", ms() - capture_began, &capture, 0);
        noted(&hwv, "nbt_hwvideo");
        noted(&http, live ? "nbt_live_file" : "fifo_http");
        noted(&decoder, "decode_runner");
        noted(&frames, wal ? "nbt_wal_present" : "native_frames");
        noted(&ndec, "nbt_decoder");
        /* A new DPI (reconnect): not a failed attempt. The phone, still in accessory mode at the same address, gets the
         * USB reset (the software version of pulling the cable): it comes back in normal mode, step 2 switches it and the
         * next session gives it the new DPI. A device that left by itself (a wireless adapter) comes back alone. */
        if (reconnect) {
            int b2 = -1, d2 = -1;
            reconnect = 0;
            attempts = resets = 0;
            if (find_phone(&b2, &d2) == PHONE_ACCESSORY && b2 == sess_bus && d2 == sess_device)
                reset_phone(sess_bus, sess_device, PHONE_ACCESSORY, 0);
            else
                printf("[native] reconnect: the device left the bus by itself, no USB reset\n");
        }
        /* The device left the bus by itself (gone, back in normal mode or at another address): not a stuck phone, so
         * no USB reset and no "Reconnect the phone" (car 2026-11-24: a wireless Android Auto adapter drops off and
         * comes back on its own while it connects the phone; our resets on top of that only delayed it). The reset
         * stays for a phone that still sits there in accessory mode after a failed session. */
        if (attempts > 0) {
            int b2 = -1, d2 = -1;
            if (find_phone(&b2, &d2) != PHONE_ACCESSORY || b2 != sess_bus || d2 != sess_device) {
                printf("[native] the device reconnected by itself after session %u: no USB reset\n", session);
                attempts = 0;
            }
        }
        if (!stopping)
            sleep(2);
    }

done:
    end(&carplay);
    /* nbt_decoder stays for the next service run (keep_decoder) */
    if (dmode && alive(&ndec))
        kept = 1;
    else
        end(&ndec);
    end(&hwv);
    if (center)
        hmi_visible();
    end(&capture);
    end(&http);
    end(&decoder);
    end(&frames);
    end(&knob);
    end(&lease);
    unlink("input.fifo");
    if (guard >= 0) {
        drain(guard);
        close(guard);
    }
    if (!kept && access("decoder.pid", F_OK) != 0) {   /* decoder.pid: not taken over yet (an early end) */
        unlink("annexb.fifo");
        unlink("http.ready");
    }
    unlink("raw.fifo");
    unlink("service.lock");
    report("stopped", session);
    unlink(HMI_STATE_FILE);
    noted(&carplay, "nbt_carplay");
    noted(&ndec, "nbt_decoder");
    noted(&hwv, "nbt_hwvideo");
    noted(&capture, "oneplus_native");
    noted(&http, live ? "nbt_live_file" : "fifo_http");
    noted(&decoder, "decode_runner");
    noted(&frames, wal ? "nbt_wal_present" : "native_frames");
    noted(&knob, "nbt_knob");
    noted(&lease, "accessory_window");
    journal("service stop sessions=%u by=%s kept_decoder=%d", session, stopping ? "signal" : "self", kept);
    return 0;
}
