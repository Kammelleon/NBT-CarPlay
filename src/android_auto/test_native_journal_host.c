/* Host test of nbt_journal.h (native_service's session journal and log guard, the parts without system calls).
 *   gcc -O1 -Wall -Wextra test_native_journal_host.c -o test_native_journal_host && ./test_native_journal_host
 * Checks on a PC only: the line format, the limit of 30 lines per minute with its "+N" note, what is taken from the
 * end of nbt_carplay's log, the text for a wait status and the per-session log names. */
#include <stdio.h>
#include <string.h>

#include "nbt_journal.h"

static int g_fail, g_checks;

static void check(int ok, const char* what)
{
    ++g_checks;
    if (!ok) {
        ++g_fail;
        printf("FAIL %s\n", what);
    }
}

static void check_text(const char* got, const char* want, const char* what)
{
    ++g_checks;
    if (strcmp(got, want)) {
        ++g_fail;
        printf("FAIL %s\n  got  \"%s\"\n  want \"%s\"\n", what, got, want);
    }
}

static void test_line(void)
{
    char line[NJ_LINE], small[16], big[2000];
    size_t n, i;

    n = nj_line(line, sizeof(line), 12345, "service start pid=1234", 0);
    check_text(line, "12.345 service start pid=1234\n", "line: plain");
    check(n == strlen(line), "line: returned length");

    nj_line(line, sizeof(line), 7, "x", 0);
    check_text(line, "0.007 x\n", "line: milliseconds have three digits");
    nj_line(line, sizeof(line), 857900, "session 7 end kind=carplay session_ms=828700 exit=0 by=self result=UNPLUGGED", 0);
    check_text(line, "857.900 session 7 end kind=carplay session_ms=828700 exit=0 by=self result=UNPLUGGED\n",
               "line: session end");
    nj_line(line, sizeof(line), 4000000000LL, "after 46 days", 0);
    check_text(line, "4000000.000 after 46 days\n", "line: a time beyond 32 bit milliseconds");

    nj_line(line, sizeof(line), 60000, "session 9 start kind=carplay bus=0 dev=2", 17);
    check_text(line, "60.000 session 9 start kind=carplay bus=0 dev=2 (+17 lines not written)\n", "line: note");

    nj_line(line, sizeof(line), 1000, "a\nb\rc\td\x01" "e\x7f" "f\xc5\x82g", 0);
    check_text(line, "1.000 a?b?c?d?e?f??g\n", "line: only printable ASCII, one line");

    /* a text that is too long is cut; the note and the newline stay */
    memset(big, 'A', sizeof(big) - 1);
    big[sizeof(big) - 1] = 0;
    n = nj_line(line, sizeof(line), 1000, big, 3);
    check(n == NJ_LINE - 1 && strlen(line) == n, "line: a long text fills the line and no more");
    check(line[n - 1] == '\n' && !memchr(line, '\n', n - 1), "line: a long text still gives exactly one newline");
    check(n > 24 && !strcmp(line + n - 24, " (+3 lines not written)\n"), "line: a long text keeps the note");
    for (i = 6; i < n - 24 && line[i] == 'A'; ++i) {
    }
    check(i == n - 24, "line: nothing but the text between the time and the note");

    check(nj_line(small, 4, 1000, "x", 0) == 0 && small[0] == 0, "line: no room at all gives no line");
    n = nj_line(small, sizeof(small), 1000, "abcdefghijklmnop", 0);
    check_text(small, "1.000 abcdefgh\n", "line: a small buffer cuts the text");
    check(n == 15, "line: a small buffer, length");
}

static void test_limit(void)
{
    NjLimit l;
    unsigned note = 99, written = 0, noted = 0, left_out = 0;
    long long t, times[4000];
    int i, n = 0, worst = 0;

    /* 40 lines within one second: 30 written, 10 counted */
    memset(&l, 0, sizeof(l));
    for (i = 0; i < 40; ++i)
        if (nj_allow(&l, 100000 + i * 10, &note)) {
            ++written;
            check(note == 0, "limit: no note while nothing was left out");
        }
    check(written == 30, "limit: 30 of 40 lines in one second are written");
    check(!nj_allow(&l, 100000 + 59999, &note), "limit: still closed 59.999 s after the first line");
    check(nj_allow(&l, 100000 + 60000, &note) && note == 11, "limit: open again after 60 s, the note says +11");
    check(!nj_allow(&l, 100000 + 60009, &note), "limit: the next line waits until 60 s after the second oldest");
    check(nj_allow(&l, 100000 + 60010, &note) && note == 1, "limit: then written, the note says +1");
    check(nj_allow(&l, 100000 + 60020, &note) && note == 0, "limit: no note when nothing was left out");

    /* a line every 100 ms for 10 minutes: never more than 30 written in any 60 s, and every line is either written
     * or in a note (the ones after the last written line are still counted in the limit) */
    memset(&l, 0, sizeof(l));
    for (t = 500000; t < 500000 + 600000; t += 100) {
        if (nj_allow(&l, t, &note)) {
            times[n++] = t;
            noted += note;
        } else
            ++left_out;
    }
    for (i = 0; i < n; ++i) {
        int k = i, c = 0;
        while (k < n && times[k] - times[i] < 60000) {
            ++c;
            ++k;
        }
        if (c > worst)
            worst = c;
    }
    check(worst == 30, "limit: 30 lines at most in any 60 s");
    check(n == 300, "limit: 300 lines written in 10 minutes of a line every 100 ms");
    check(n + (int)left_out == 6000 && noted + l.not_written == left_out, "limit: every line written or counted");

    /* slow lines are never held back */
    memset(&l, 0, sizeof(l));
    written = 0;
    for (i = 0; i < 200; ++i)
        written += (unsigned)nj_allow(&l, 1000 + i * 2100LL, &note);
    check(written == 200, "limit: a line every 2.1 s is always written");
}

static void test_summary(void)
{
    char out[NJ_SUMMARY_MAX], tail[NJ_SUMMARY_TAIL], tiny[8];
    size_t n, i;

    {
        static const char log[] = "101.200 ncm: rx 1200 tx 900\n102.000 screen: 30.0 fps\n"
                                  "857.800 summary: result=UNPLUGGED phase=VIDEO frames=24890 ncm_err=0\n";
        n = nj_summary(log, sizeof(log) - 1, out, sizeof(out));
        check_text(out, "result=UNPLUGGED phase=VIDEO frames=24890 ncm_err=0", "summary: last line of the log");
        check(n == strlen(out), "summary: returned length");
    }
    {
        static const char log[] = "101.200 ncm: rx 1200 tx 900\n102.000 screen: 30.0 fps\n";
        out[0] = 'x';
        check(nj_summary(log, sizeof(log) - 1, out, sizeof(out)) == 0 && out[0] == 0, "summary: none in the log");
    }
    check(nj_summary("", 0, out, sizeof(out)) == 0 && out[0] == 0, "summary: empty log");
    {
        /* the 600 bytes begin inside the summary line's mark: not taken for a summary */
        static const char log[] = "mary: result=UNPLUGGED phase=VIDEO\n";
        check(nj_summary(log, sizeof(log) - 1, out, sizeof(out)) == 0, "summary: the mark is cut off at the start");
    }
    {
        static const char log[] = "5.000 usb: gone\n5.001 summary:";
        check(nj_summary(log, sizeof(log) - 1, out, sizeof(out)) == 0, "summary: the mark is cut off at the end");
    }
    {
        static const char log[] = "5.000 usb: gone\n5.001 summary: \n";
        check(nj_summary(log, sizeof(log) - 1, out, sizeof(out)) == 0, "summary: nothing after the mark");
    }
    {
        /* the program ended inside its last write: the whole words that are there are taken */
        static const char log[] = "5.000 usb: gone\n5.001 summary: result=USB_GONE pha";
        static const char two[] = "5.001 summary: result=USB_GONE phase=USB ran_ms=12 usb_";
        nj_summary(log, sizeof(log) - 1, out, sizeof(out));
        check_text(out, "result=USB_GONE", "summary: a line without its end");
        nj_summary(two, sizeof(two) - 1, out, sizeof(out));
        check_text(out, "result=USB_GONE phase=USB ran_ms=12", "summary: a line without its end, more words");
    }
    {
        static const char log[] = "5.001 summary: result=USB_GONE phase=USB  \r\n";
        nj_summary(log, sizeof(log) - 1, out, sizeof(out));
        check_text(out, "result=USB_GONE phase=USB", "summary: CR LF and spaces at the end");
    }
    {
        static const char log[] = "5.001 summary: result=OLD phase=USB\n6.000 late line\n7.000 summary: result=NEW phase=VIDEO\n"
                                  "7.001 one more line\n";
        nj_summary(log, sizeof(log) - 1, out, sizeof(out));
        check_text(out, "result=NEW phase=VIDEO", "summary: the last one counts, lines after it do not");
    }
    {
        /* longer than agreed: cut to NJ_SUMMARY_MAX - 1 characters */
        static const char head[] = "9.000 summary: result=LONG ";
        memcpy(tail, head, sizeof(head) - 1);
        memset(tail + sizeof(head) - 1, 'k', sizeof(tail) - sizeof(head) + 1);
        n = nj_summary(tail, sizeof(tail), out, sizeof(out));
        check(n == 11 && !strcmp(out, "result=LONG"), "summary: an over-long last word is left out");
        n = nj_summary(tail, sizeof(tail), tiny, sizeof(tiny));
        check(n == 0 && !tiny[0], "summary: a buffer too small for the first word gives nothing");
        {
            /* its own longest kind of line, cut by the buffer inside a word: whole words only */
            static const char full[] = "9.000 summary: result=UNPLUGGED phase=VIDEO ran_ms=828700 usb_ms=10790\n";
            char small[40];
            n = nj_summary(full, sizeof(full) - 1, small, sizeof(small));
            check(!strcmp(small, "result=UNPLUGGED phase=VIDEO") && n == strlen(small), "summary: cut by the buffer");
        }
    }
    {
        /* bytes that are no text: nothing is found in them, and a summary with them inside is not taken */
        for (i = 0; i < sizeof(tail); ++i)
            tail[i] = (char)(i * 37 + 11);
        for (i = 0; i + 9 <= sizeof(tail); ++i)
            if (!memcmp(tail + i, "summary: ", 9))
                tail[i] = 0;
        check(nj_summary(tail, sizeof(tail), out, sizeof(out)) == 0, "summary: binary bytes without the mark");
        memcpy(tail + 300, "summary: result=X\0a\x01" "b\xff" "c\tphase=Y\n", 32);
        check(nj_summary(tail, 332, out, sizeof(out)) == 0 && out[0] == 0, "summary: binary bytes inside the line");
    }
    {
        /* only nbt_carplay's own kind of line goes to flash: nothing that could be a name or a telephone number */
        static const char quoted[] = "5.000 device name: \"summary: result=X Anna's iPhone\"\n";
        static const char other[] = "5.000 summary: Anna +48123456789\n";
        static const char sign[] = "5.000 summary: result=X phase=Y n=+48123456789\n";
        static const char gaps[] = "5.000 summary: result=X  phase=Y\n";
        static const char good[] = "5.000 summary: result=TRUST_TIMEOUT phase=TRUST_ASKED ran_ms=41200 pair_ms=29950\n";
        check(nj_summary(quoted, sizeof(quoted) - 1, out, sizeof(out)) == 0 && !out[0], "summary: a quoted mark with a name");
        check(nj_summary(other, sizeof(other) - 1, out, sizeof(out)) == 0 && !out[0], "summary: no result= after the mark");
        nj_summary(sign, sizeof(sign) - 1, out, sizeof(out));
        check_text(out, "result=X phase=Y", "summary: a last word it never has is left out");
        {
            static const char name[] = "5.000 summary: result=X Anna phase=Y\n";
            static const char digits[] = "5.000 summary: result=X phase=Y 48123456789 ran_ms=5\n";
            static const char small[] = "5.000 summary: result=Anna phase=Y\n";
            static const char word[] = "5.000 summary: result=X phase=Y name=Anna\n";
            static const char midline[] = "5.000 pair: refused: summary: result=X phase=Y\n";
            check(nj_summary(name, sizeof(name) - 1, out, sizeof(out)) == 0 && !out[0], "summary: a word between its words");
            check(nj_summary(digits, sizeof(digits) - 1, out, sizeof(out)) == 0 && !out[0], "summary: a bare number between its words");
            check(nj_summary(small, sizeof(small) - 1, out, sizeof(out)) == 0 && !out[0], "summary: a result that is no code");
            nj_summary(word, sizeof(word) - 1, out, sizeof(out));
            check_text(out, "result=X phase=Y", "summary: a value that is no number is left out");
            check(nj_summary(midline, sizeof(midline) - 1, out, sizeof(out)) == 0 && !out[0], "summary: the mark inside another line");
        }
        check(nj_summary(gaps, sizeof(gaps) - 1, out, sizeof(out)) == 0 && !out[0], "summary: two spaces in a row");
        nj_summary(good, sizeof(good) - 1, out, sizeof(out));
        check_text(out, "result=TRUST_TIMEOUT phase=TRUST_ASKED ran_ms=41200 pair_ms=29950", "summary: its own line is taken");
    }
    {
        /* with the line: the journal's whole line stays below NJ_LINE */
        char text[NJ_LINE], line[NJ_LINE];
        memset(out, 'v', sizeof(out) - 1);
        out[sizeof(out) - 1] = 0;
        snprintf(text, sizeof(text), "session %u end kind=%s session_ms=%s %s %s", 4294967295u, "carplay-wireless",
                 "9223372036854775807", "signal=11 by=service", out);
        n = nj_line(line, sizeof(line), 4000000000LL, text, 4294967295u);
        check(n < NJ_LINE - 1 && strstr(line, "vvv (+4294967295 lines not written)\n") != 0,
              "summary: the longest session line fits uncut");
    }
}

static void test_status(void)
{
    char s[24];
    nj_status(s, sizeof(s), 1, 0, 0, 0, 0);
    check_text(s, "exit=0", "status: exit 0");
    nj_status(s, sizeof(s), 1, 127, 0, 0, 127 << 8);
    check_text(s, "exit=127", "status: exit 127");
    nj_status(s, sizeof(s), 0, 0, 1, 11, 11);
    check_text(s, "signal=11", "status: signal 11");
    nj_status(s, sizeof(s), 0, 0, 1, 15, 15);
    check_text(s, "signal=15", "status: signal 15");
    nj_status(s, sizeof(s), 0, 0, 0, 0, 0x137f);
    check_text(s, "status=0x137f", "status: neither exited nor signalled");
    nj_status(s, sizeof(s), 0, 0, 0, 0, -1);
    check_text(s, "status=0xffffffff", "status: the longest text fits");
}

static void test_names(void)
{
    /* the names nbt_native_service.c gives its children's logs */
    static const char* const session_logs[] = {"capture-%u.log", "decoder-%u.log", "hwvideo-%u.log", "nbt_decoder-%u.log",
                                               "carplay-%u.log"};
    static const size_t kind_len[] = {8, 8, 8, 12, 8};
    static const char* const other[] = {"native.log",  "knob.log",  "window.log",       "live_file.log",    "reset.log",
                                        "switch.log",  "present.log", "frames.log",     "carplay-7.log.1",  "carplay-7.log.head",
                                        "carplay-.log", "carplay-x.log", "carplay-7.txt", "-7.log",          "carplay-7x.log",
                                        "carplay7.log", ""};
    static const unsigned numbers[] = {1, 7, 10, 123456};
    char name[40];
    unsigned session, i, k;
    for (i = 0; i < sizeof(session_logs) / sizeof(session_logs[0]); ++i)
        for (k = 0; k < sizeof(numbers) / sizeof(numbers[0]); ++k) {
            snprintf(name, sizeof(name), session_logs[i], numbers[k]);
            session = 0;
            check(nj_session_log(name, &session) == kind_len[i] && session == numbers[k], name);
        }
    for (i = 0; i < sizeof(other) / sizeof(other[0]); ++i) {
        session = 4242;
        check(nj_session_log(other[i], &session) == 0 && session == 4242, other[i]);
    }

    /* session N starts: N-1 and N-2 are the last two, N-3 and older go */
    check(!nj_old_session(1, 1) && !nj_old_session(1, 2) && !nj_old_session(1, 3), "old: sessions 1..3, nothing is old");
    check(nj_old_session(1, 4) && !nj_old_session(2, 4) && !nj_old_session(3, 4) && !nj_old_session(4, 4),
          "old: session 4 starts, only session 1 is old");
    check(nj_old_session(1, 100) && nj_old_session(97, 100) && !nj_old_session(98, 100), "old: session 100 starts");
    check(!nj_old_session(0, 0) && !nj_old_session(5, 2), "old: no wrap below session 3");
}

int main(void)
{
    test_line();
    test_limit();
    test_summary();
    test_status();
    test_names();
    printf("%d checks, %d failed\n%s\n", g_checks, g_fail, g_fail ? "FAILED" : "ok");
    return g_fail ? 1 : 0;
}
