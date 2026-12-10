/* SPDX-License-Identifier: GPL-3.0-only
 * nbt_carplay host test: the log's repeat limit, the result and phase names */
#ifdef _WIN32   /* MinGW: mkdir takes one argument */
#include <direct.h>
#include <io.h>
#include <sys/stat.h>
#include <unistd.h>
#define mkdir(path, mode) _mkdir(path)
#endif
#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "plugins/carplay/util/util.c"
#include "plugins/carplay/util/log.c"
#include "plugins/carplay/util/names.c"
#include "plugins/carplay/util/phase.c"
#include "plugins/carplay/util/random.c"
#include "plugins/carplay/util/files.c"

struct cp_options g_opt;
volatile int g_stop;

/* util/util.c's random numbers are not under test */
void mbedtls_entropy_init(mbedtls_entropy_context* c)
{
    (void)c;
}

void mbedtls_ctr_drbg_init(mbedtls_ctr_drbg_context* c)
{
    (void)c;
}

int mbedtls_entropy_func(void* data, unsigned char* output, size_t len)
{
    (void)data;
    memset(output, 0, len);
    return 0;
}

int mbedtls_ctr_drbg_seed(mbedtls_ctr_drbg_context* c, int (*f)(void*, unsigned char*, size_t), void* p,
                          const unsigned char* custom, size_t len)
{
    (void)c;
    (void)f;
    (void)p;
    (void)custom;
    (void)len;
    return 0;
}

int mbedtls_ctr_drbg_random(void* p, unsigned char* output, size_t len)
{
    (void)p;
    memset(output, 0, len);
    return 0;
}

static int g_failed, g_checks;

static void check(const char* what, int ok)
{
    ++g_checks;
    printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok)
        g_failed = 1;
}

static const char* g_file = "test_util_host.tmp";
static int g_saved = -1;
static char g_text[65536];

static void capture(void)
{
    int fd;
    fflush(stdout);
    g_saved = dup(1);
    fd = open(g_file, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0 || g_saved < 0) {
        fprintf(stderr, "%s cannot be written\n", g_file);
        exit(2);
    }
    dup2(fd, 1);
    close(fd);
}

/* back to the real output; what was logged is in g_text; returns its number of lines */
static unsigned captured(void)
{
    FILE* f;
    size_t n = 0;
    unsigned lines = 0, i;
    fflush(stdout);
    dup2(g_saved, 1);
    close(g_saved);
    f = fopen(g_file, "r");
    if (f) {
        n = fread(g_text, 1, sizeof(g_text) - 1, f);
        fclose(f);
    }
    g_text[n] = 0;
    for (i = 0; i < n; ++i)
        lines += g_text[i] == '\n';
    return lines;
}

/* line k (from 0) of g_text without its end, "" if there is none (two results can be in use at once) */
static const char* line_at(unsigned k)
{
    static char both[2][1024];
    static unsigned turn;
    char* one = both[turn++ & 1];
    const char* p = g_text;
    size_t n;
    while (k-- && p)
        p = strchr(p, '\n') ? strchr(p, '\n') + 1 : 0;
    one[0] = 0;
    if (!p)
        return one;
    n = strcspn(p, "\n");
    if (n >= sizeof(both[0]))
        n = sizeof(both[0]) - 1;
    memcpy(one, p, n);
    one[n] = 0;
    return one;
}

static int ends_with(const char* s, const char* end)
{
    const size_t a = strlen(s), b = strlen(end);
    return a >= b && !strcmp(s + a - b, end);
}

static void reset(void)
{
    memset(g_site, 0, sizeof(g_site));
    g_say_counted = 0;
    g_log_over = 0;
    memset(g_ph_at, 0, sizeof(g_ph_at));
    g_cp_phase = 0;
    g_began = 0;
    g_pair_ms = -1;
    g_cp_result = 0;
    g_stuck_phase = -1;
    g_stuck_next = 0;
}

static void test_gate_full_table(const char* pool);

static void test_gate(void)
{
    static char pool[SAY_SITES + 64];   /* addresses that stand for format strings */
    const char *a = pool, *b = pool + 1;
    unsigned more = 99, i, printed = 0, counted = 0, carried = 0;
    long long t;
    reset();
    check("a call site's first line is printed", say_gate(a, 5000, &more) == 1 && more == 0);
    for (i = 1; i < SAY_BURST; ++i)
        printed += (unsigned)say_gate(a, 5000 + i, &more);
    check("the lines of its burst are printed", printed == SAY_BURST - 1);
    check("the next one within the second is counted, not printed", say_gate(a, 5100, &more) == 0);
    check("and one more", say_gate(a, 5998, &more) == 0 && g_say_counted == 2);
    check("another call site is not affected", say_gate(b, 5998, &more) == 1 && more == 0);
    check("after a second it prints again, with the two it left out", say_gate(a, 6000, &more) == 1 && more == 2);
    check("and at once counts again (one line a second)", say_gate(a, 6001, &more) == 0);
    check("the line after that carries only what came since", say_gate(a, 7000, &more) == 1 && more == 1);
    /* a fault that prints 170 lines a second for a minute, as the NCM receive path can */
    reset();
    for (t = 0; t < 60000; t += 1000)
        for (i = 0; i < 170; ++i) {
            if (say_gate(a, 100000 + t + i * 5, &more)) {
                ++printed;
                carried += more;
            } else
                ++counted;
        }
    printed -= SAY_BURST - 1;   /* of the checks above */
    printf("     170 lines a second for 60 s: %u printed, %u counted\n", printed, counted);
    check("a lasting fault: the burst, then one line a second", printed == SAY_BURST + 59);
    check("every line is either printed or counted", printed + counted == 170 * 60 && g_say_counted == counted);
    check("the printed lines carry the count of all but the last second's", carried + 169 == counted);
    /* quiet for a long time: not more than the burst again */
    printed = 0;
    for (i = 0; i < SAY_BURST + 10; ++i)
        printed += (unsigned)say_gate(a, 100000 + 60000 + 3600000 + i, &more);
    check("after an hour of quiet: one burst, not more", printed == SAY_BURST);
    test_gate_full_table(pool);
}

/* the table full; pool: test_gate's addresses */
static void test_gate_full_table(const char* pool)
{
    unsigned more = 99, i, printed;
    reset();
    for (i = 0; i < SAY_SITES; ++i)
        if (!say_gate(pool + 8 + i, 1000, &more))
            break;
    check("each of SAY_SITES call sites gets its first line", i == SAY_SITES);
    printed = 0;
    for (i = 0; i < 1000; ++i)
        printed += (unsigned)say_gate(pool + 2, 1000, &more);
    check("a call site that finds the table full is never limited", printed == 1000 && g_say_counted == 0);
    printed = 0;
    for (i = 0; i < SAY_BURST + 5; ++i)
        printed += (unsigned)say_gate(pool + 8, 1000, &more);
    check("the sites in the full table are limited as before", printed == SAY_BURST - 1 && g_say_counted == 6);
}

static void test_say(void)
{
    unsigned i, lines;
    char want[64];
    reset();
    snprintf(want, sizeof(want), " test: always %u", SAY_BURST + 29);
    capture();
    for (i = 0; i < SAY_BURST + 5; ++i)
        say("test: line %u of one call site", i);
    say("test: another call site");
    for (i = 0; i < SAY_BURST + 30; ++i)
        say_always("test: always %u", i);
    lines = captured();
    check("say: the burst and the other site are printed, 5 lines counted",
          lines == SAY_BURST + 1 + SAY_BURST + 30 && g_say_counted == 5);
    check("say: the first line is the call site's first", ends_with(line_at(0), " test: line 0 of one call site"));
    check("say: the other call site's line is there", ends_with(line_at(SAY_BURST), " test: another call site"));
    check("say_always: nothing left out", ends_with(line_at(lines - 1), want));
    /* the same call site again after more than a second: the note */
    reset();
    capture();
    for (i = 0; i < SAY_BURST + 7; ++i) {
        if (i == SAY_BURST + 6) {
            fflush(stdout);
            sleep_ms(1100);
        }
        say("test: flood %u", i);
    }
    lines = captured();
    snprintf(want, sizeof(want), " test: flood %u (+6 more)", SAY_BURST + 6);
    printf("     the line after the pause: \"%s\"\n", line_at(lines ? lines - 1 : 0));
    check("say: the next printed line of the call site ends with (+N more)",
          lines == SAY_BURST + 1 && ends_with(line_at(lines - 1), want));
}

enum { THREADS = 4, PER_THREAD = 20000, ALWAYS_PER_THREAD = 150 };

static void* talker(void* arg)
{
    int i;
    for (i = 0; i < PER_THREAD; ++i)
        say("test: thread line");
    for (i = 0; i < ALWAYS_PER_THREAD; ++i)
        say_always("test: thread %d always", (int)(size_t)arg);
    return 0;
}

static void test_threads(void)
{
    pthread_t t[THREADS];
    unsigned lines, i, limited = 0, always = 0, noted = 0, whole = 1;
    reset();
    capture();
    for (i = 0; i < THREADS; ++i)
        pthread_create(&t[i], 0, talker, (void*)(size_t)i);
    for (i = 0; i < THREADS; ++i)
        pthread_join(t[i], 0);
    lines = captured();
    for (i = 0; i < lines; ++i) {
        const char* l = line_at(i);
        const char* note = strstr(l, " (+");
        if (strstr(l, " test: thread line") &&
            (ends_with(l, " test: thread line") || (note && ends_with(l, " more)")))) {
            ++limited;
            if (note)
                noted += (unsigned)atoi(note + 3);
        } else if (strstr(l, " test: thread ") && ends_with(l, " always"))
            ++always;
        else
            whole = 0;
    }
    printf("     %d threads, %d lines each from one call site: %u printed, %llu counted\n", (int)THREADS,
           (int)PER_THREAD, limited, g_say_counted);
    check("threads: every line is whole (none mixed with another)", whole);
    check("threads: each line was either printed or counted", limited + g_say_counted == THREADS * PER_THREAD);
    check("threads: the notes do not claim more than was counted", noted <= g_say_counted);
    check("threads: say_always lost nothing", always == THREADS * ALWAYS_PER_THREAD);
}

static int name_ok(const char* s)
{
    if (!s || !*s)
        return 0;
    for (; *s; ++s)
        if (!((*s >= 'A' && *s <= 'Z') || (*s >= '0' && *s <= '9') || *s == '_'))
            return 0;
    return 1;
}

static void test_names(void)
{
    int i, k, named = 1, unique = 1, known = 1;
    for (i = 1; i < CP_R_N; ++i) {
        const char* n = cp_result_name(i);
        named &= name_ok(n);
        if (i != CP_R_UNKNOWN && !strcmp(n, "UNKNOWN")) {
            printf("     result %d has no name\n", i);
            known = 0;
        }
        for (k = 1; k < i; ++k)
            if (!strcmp(n, cp_result_name(k))) {
                printf("     results %d and %d are both %s\n", k, i, n);
                unique = 0;
            }
    }
    check("every result has a name", known);
    check("the result names are A-Z, 0-9 and _", named);
    check("no two results share a name", unique);
    check("the results' numbers are below 64 (not 125, 126, 127 either)", CP_R_N <= 64);
    check("1 and 2 are what they were: not known, wrong arguments",
          CP_R_UNKNOWN == 1 && CP_R_USAGE == 2 && !strcmp(cp_result_name(2), "USAGE"));
    check("a number that is not in the list is UNKNOWN",
          !strcmp(cp_result_name(0), "UNKNOWN") && !strcmp(cp_result_name(-3), "UNKNOWN") &&
              !strcmp(cp_result_name(CP_R_N), "UNKNOWN") && !strcmp(cp_result_name(125), "UNKNOWN"));
    named = unique = 1;
    for (i = 0; i < PH_N; ++i) {
        named &= name_ok(cp_phase_name(i));
        for (k = 0; k < i; ++k)
            unique &= strcmp(cp_phase_name(i), cp_phase_name(k)) != 0;
    }
    check("every phase has a name of its own", named && unique);
    check("a phase that is not in the list is ?", !strcmp(cp_phase_name(PH_N), "?") && !strcmp(cp_phase_name(-1), "?"));
}

static void test_summary_limits(void);

static void test_summary_text(void)
{
    struct cp_summary s;
    char b[300];
    int n;
    s.result = CP_R_UNPLUGGED;
    s.phase = PH_VIDEO;
    s.ran_ms = 828700;
    s.usb_ms = 10790;
    s.link_ms = 1160;
    s.pair_ms = -1;
    s.iap2_ms = 2720;
    s.setup_ms = 3120;
    s.first_frame_ms = 17030;
    s.frames = 24890;
    n = cp_summary_text(b, sizeof(b), &s);
    printf("     %s\n", b);
    check("summary: a whole session, without pairing",
          !strcmp(b, "summary: result=UNPLUGGED phase=VIDEO ran_ms=828700 usb_ms=10790 link_ms=1160 iap2_ms=2720 "
                     "setup_ms=3120 first_frame_ms=17030 frames=24890") && n == (int)strlen(b));
    s.result = CP_R_TCP_NO_ANSWER;
    s.phase = PH_TRUST_ASKED;
    s.ran_ms = 41200;
    s.usb_ms = 9800;
    s.link_ms = s.iap2_ms = s.setup_ms = s.first_frame_ms = s.frames = -1;
    s.pair_ms = 29950;
    cp_summary_text(b, sizeof(b), &s);
    printf("     %s\n", b);
    check("summary: what was not reached is left out",
          !strcmp(b, "summary: result=TCP_NO_ANSWER phase=TRUST_ASKED ran_ms=41200 usb_ms=9800 pair_ms=29950"));
    s.result = CP_R_USAGE;
    s.phase = PH_START;
    s.ran_ms = 0;
    s.usb_ms = s.pair_ms = -1;
    cp_summary_text(b, sizeof(b), &s);
    check("summary: nothing reached", !strcmp(b, "summary: result=USAGE phase=START ran_ms=0"));
    test_summary_limits();
}

/* the longest lines: every result and phase with the largest numbers */
static void test_summary_limits(void)
{
    struct cp_summary s;
    char b[300], small[40];
    int r, p, n, ascii = 1, shorter = 1, longest = 0;
    s.ran_ms = s.usb_ms = s.link_ms = s.pair_ms = s.iap2_ms = s.setup_ms = s.first_frame_ms = s.frames =
        0x7fffffffffffffffLL;
    for (r = 0; r <= CP_R_N; ++r)
        for (p = 0; p < PH_N; ++p) {
            const char* c;
            s.result = r;
            s.phase = p;
            n = cp_summary_text(b, sizeof(b), &s);
            if (n > longest)
                longest = n;
            shorter &= n == (int)strlen(b) && n + 10 + 1 < 300;   /* with say()'s time and the line's end */
            for (c = b; *c; ++c)
                ascii &= *c >= 0x20 && *c <= 0x7e;
        }
    printf("     the longest summary text: %d characters (the log's time adds 10)\n", longest);
    check("summary: under 300 characters whatever the numbers", shorter);
    check("summary: printable ASCII only", ascii);
    check("summary: the largest numbers are cut to 12 digits", strstr(b, " frames=999999999999") != 0);
    n = cp_summary_text(small, sizeof(small), &s);
    check("summary: a buffer that is too small is filled and closed, not overrun",
          n == (int)sizeof(small) - 1 && strlen(small) == sizeof(small) - 1);
}

/* the first reason counts; the phase only goes forward */
static void test_cause_and_phase(void)
{
    reset();
    check("no reason noted: the one given", cp_cause(CP_R_UNKNOWN) == CP_R_UNKNOWN);
    cp_fail(CP_R_MUX_READ_ERROR);
    cp_fail(CP_R_UNPLUGGED);
    cp_fail(0);
    check("the first reason noted is the one that counts", cp_cause(CP_R_UNKNOWN) == CP_R_MUX_READ_ERROR);
    /* the phase only goes forward */
    reset();
    cp_begin();
    cp_phase(PH_USB_STACK);
    cp_phase(PH_CARKIT);
    cp_phase(PH_MUX);
    cp_phase(PH_N);
    cp_phase(-1);
    check("the phase only goes forward", cp_phase_now() == PH_CARKIT && !g_ph_at[PH_MUX]);
}

static void test_last_line(void)
{
    unsigned lines, i;
    reset();
    capture();
    cp_begin();
    cp_phase(PH_USB_STACK);
    sleep_ms(30);
    cp_phase(PH_USB_PIPES);
    cp_phase(PH_TRUST_ASKED);
    cp_pair_time(1234);
    for (i = 0; i < SAY_BURST + 3; ++i)
        say("test: a line that repeats");
    cp_summary(CP_R_TRUST_TIMEOUT, -1);
    say("test: after the summary");
    say_always("test: after the summary, always");
    hexdump("test: after the summary", "abc", 3);
    lines = captured();
    printf("     %s\n     %s\n", line_at(lines - 2), line_at(lines - 1));
    check("the summary is the log's last line; nothing is printed after it",
          lines == SAY_BURST + 2 &&
              strstr(line_at(lines - 1), " summary: result=TRUST_TIMEOUT phase=TRUST_ASKED ran_ms=") &&
              strstr(line_at(lines - 1), " usb_ms=") && strstr(line_at(lines - 1), " pair_ms=1234") &&
              !strstr(line_at(lines - 1), "link_ms") && !strstr(line_at(lines - 1), "frames"));
    check("before it: how many lines were counted and not printed",
          ends_with(line_at(lines - 2), " log: 3 repeated lines were counted, not printed"));
    check("the summary line is under 300 characters", strlen(line_at(lines - 1)) < 300);
}

/* a session that stands still */
static void test_stuck(void)
{
    unsigned lines;
    long long t;
    reset();
    capture();
    cp_begin();
    cp_phase(PH_CARPLAY_START);
    t = g_ph_at[PH_CARPLAY_START];
    cp_stuck(t + 1000);
    cp_stuck(t + 29999);
    cp_stuck(t + 30000);   /* line 0 */
    cp_stuck(t + 30300);
    cp_stuck(t + 89999);
    cp_stuck(t + 90000);   /* line 1 */
    cp_stuck(t + 149999);
    cp_stuck(t + 150300);  /* line 2 */
    lines = captured();
    printf("     %s\n     %s\n", line_at(0), line_at(1));
    check("stuck: one line after 30 s in a phase, then one a minute",
          lines == 3 && ends_with(line_at(0), " stuck: phase=CARPLAY_START for 30 s") &&
              ends_with(line_at(1), " stuck: phase=CARPLAY_START for 90 s") &&
              ends_with(line_at(2), " stuck: phase=CARPLAY_START for 150 s"));
    capture();
    cp_phase(PH_AIRPLAY);
    t = g_ph_at[PH_AIRPLAY];
    cp_stuck(t + 5000);
    cp_stuck(t + 29000);
    cp_stuck(t + 31000);   /* line 0: the new phase has its own 30 s */
    cp_phase(PH_VIDEO);
    cp_stuck(t + 200000);
    cp_stuck(t + 2000000);
    lines = captured();
    check("stuck: a new phase waits its own 30 s; nothing after the first frame",
          lines == 1 && ends_with(line_at(0), " stuck: phase=AIRPLAY for 31 s"));
}

static void test_session(void)
{
    test_cause_and_phase();
    test_last_line();
    test_stuck();
}

int main(int argc, char** argv)
{
    if (argc > 1)
        g_file = argv[1];
    printf("SAY_BURST %d, SAY_SITES %d\n", (int)SAY_BURST, (int)SAY_SITES);
    test_gate();
    test_say();
    test_threads();
    test_names();
    test_summary_text();
    test_session();
    remove(g_file);
    printf("%d checks, %s\n", g_checks, g_failed ? "FAILED" : "all passed");
    return g_failed;
}
