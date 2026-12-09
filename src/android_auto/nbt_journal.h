/* nbt_journal.h: the parts of native_service's session journal and log size guard that need no system call (text and
 * arithmetic only), so that test_native_journal_host.c can check them on a PC. Used by nbt_native_service.c only.
 *
 * The journal is /var/opt/hmi/data/rw/NbtAndroidAutoRT/sessions.log: one line per event,
 *   <seconds since boot>.<ms> <text>
 * for example
 *   12.345 service start pid=1234
 *   29.200 session 7 start kind=carplay bus=0 dev=2
 *   857.900 session 7 end kind=carplay session_ms=828700 exit=0 by=self result=UNPLUGGED phase=VIDEO ran_ms=828100
 */
#ifndef NBT_JOURNAL_H
#define NBT_JOURNAL_H

#include <stddef.h>
#include <stdio.h>
#include <string.h>

#define NJ_PER_MINUTE 30    /* journal lines written in any 60 s, at most */
#define NJ_LINE 512         /* one journal line with its newline and the closing 0, at most */
#define NJ_SUMMARY_TAIL 600 /* bytes read from the end of a session's log to find its "summary: " line */
#define NJ_SUMMARY_MAX 320  /* text taken from that line, with the closing 0 */

/* anything but printable ASCII becomes '?': a journal line is one line of plain text whatever a child wrote */
static char nj_printable(char c)
{
    return c >= 0x20 && c <= 0x7e ? c : '?';
}

/* ---- at most NJ_PER_MINUTE lines in any 60 s ---------------------------------------------------------------------- */

typedef struct {
    long long at[NJ_PER_MINUTE]; /* when the last lines were written (ms), a ring */
    int next;                    /* where the next time goes: the oldest entry once the ring is full */
    int filled;                  /* entries in use */
    unsigned not_written;        /* lines left out since the last written one */
} NjLimit;

/* 1: write this line, *not_written = the lines left out since the last written one (for the note in nj_line);
 * 0: this line is only counted. now_ms must not go back (CLOCK_MONOTONIC). */
static int nj_allow(NjLimit* l, long long now_ms, unsigned* not_written)
{
    if (l->filled == NJ_PER_MINUTE && now_ms - l->at[l->next] < 60000) {
        if (l->not_written < 0xffffffffu)
            ++l->not_written;
        return 0;
    }
    l->at[l->next] = now_ms;
    l->next = (l->next + 1) % NJ_PER_MINUTE;
    if (l->filled < NJ_PER_MINUTE)
        ++l->filled;
    *not_written = l->not_written;
    l->not_written = 0;
    return 1;
}

/* ---- one line ----------------------------------------------------------------------------------------------------- */

/* "<s>.<ms> <text>[ (+N lines not written)]\n" into out (size bytes, NJ_LINE is meant). The text is made printable and
 * cut so that the line always fits and always ends with one newline. Returns the line's length, 0 if size is too
 * small for any line. */
static size_t nj_line(char* out, size_t size, long long now_ms, const char* text, unsigned not_written)
{
    char note[40];
    size_t n, notelen, room;
    int w;
    note[0] = 0;
    if (not_written)
        snprintf(note, sizeof(note), " (+%u lines not written)", not_written);
    notelen = strlen(note);
    if (now_ms < 0)
        now_ms = 0;
    w = snprintf(out, size, "%ld.%03d ", (long)(now_ms / 1000), (int)(now_ms % 1000));
    if (w < 0 || (size_t)w + notelen + 2 > size) {
        if (size)
            out[0] = 0;
        return 0;
    }
    n = (size_t)w;
    room = size - notelen - 2; /* the text ends before this index: the note, the newline and the 0 follow */
    for (; *text && n < room; ++text)
        out[n++] = nj_printable(*text);
    memcpy(out + n, note, notelen);
    n += notelen;
    out[n++] = '\n';
    out[n] = 0;
    return n;
}

/* ---- a child's wait status ---------------------------------------------------------------------------------------- */

/* "exit=N" or "signal=N"; the caller takes the four values from WIFEXITED / WEXITSTATUS / WIFSIGNALED / WTERMSIG
 * (sys/wait.h is not there on every host). Neither: "status=0x..." with the raw value. */
static void nj_status(char* out, size_t size, int exited, int code, int signaled, int signal_number, int raw)
{
    if (exited)
        snprintf(out, size, "exit=%d", code);
    else if (signaled)
        snprintf(out, size, "signal=%d", signal_number);
    else
        snprintf(out, size, "status=0x%x", (unsigned)raw);
}

/* ---- nbt_carplay's last line ---------------------------------------------------------------------------------------- */

/* nbt_carplay ends its log with "<time> summary: result=<CODE> phase=<PHASE> key=value ...". tail = the last bytes of
 * that log (n of them, any bytes, need not start at a line's start). out = what follows "summary: " in the last line
 * that is such a line, at most size-1 characters. Returns its length; 0 (and out = "") when there is none.
 * The text goes to the journal on flash, which must never hold a name or a number of a phone. So only what
 * nbt_carplay's own line can be is taken (cp_summary_text):
 *   - in front of the mark, back to the line's start, only the time: digits, '.' and spaces (a line of another kind
 *     that quotes the mark has text there);
 *   - after it words with single spaces between them: "result=" and "phase=" with capital letters, digits and '_',
 *     then "<small letters and _>=<digits>";
 *   - a last word that is not one of these is left out, and so is a last word that may be cut (no end of line after
 *     it: the program ended inside its last write, or the line is longer than size); any other word that is not one
 *     of these means the line is not taken at all. */
static int nj_summary_word(const char* w, size_t len, int index)
{
    size_t i = 0, eq;
    if (index < 2) {
        const char* key = index ? "phase=" : "result=";
        const size_t klen = strlen(key);
        if (len <= klen || memcmp(w, key, klen))
            return 0;
        for (i = klen; i < len; ++i)
            if (!((w[i] >= 'A' && w[i] <= 'Z') || (w[i] >= '0' && w[i] <= '9') || w[i] == '_'))
                return 0;
        return 1;
    }
    while (i < len && ((w[i] >= 'a' && w[i] <= 'z') || w[i] == '_'))
        ++i;
    eq = i;
    if (!eq || eq >= len || w[eq] != '=' || eq + 1 >= len)
        return 0;
    for (i = eq + 1; i < len; ++i)
        if (w[i] < '0' || w[i] > '9')
            return 0;
    return 1;
}

static size_t nj_summary(const char* tail, size_t n, char* out, size_t size)
{
    static const char mark[] = "summary: ";
    const size_t m = sizeof(mark) - 1;
    size_t i, from = 0, k = 0, good = 0, at = 0;
    int found = 0, index = 0, whole;
    if (!size)
        return 0;
    out[0] = 0;
    for (i = 0; i + m <= n; ++i)
        if (!memcmp(tail + i, mark, m)) {
            size_t b = i;
            while (b && ((tail[b - 1] >= '0' && tail[b - 1] <= '9') || tail[b - 1] == '.' || tail[b - 1] == ' '))
                --b;
            if (b == 0 || tail[b - 1] == '\n' || tail[b - 1] == '\r') {
                from = i + m;
                found = 1;
            }
        }
    if (!found)
        return 0;
    for (i = from; i < n && tail[i] != '\n' && tail[i] != '\r' && k + 1 < size; ++i)
        out[k++] = tail[i];
    whole = i < n && (tail[i] == '\n' || tail[i] == '\r'); /* at the line's end: its last word is all there */
    while (k && out[k - 1] == ' ')
        --k;
    out[k] = 0;
    /* word by word; good = the length up to the end of the last word that is as it must be */
    while (at < k) {
        size_t end = at;
        while (end < k && out[end] != ' ')
            ++end;
        if (!nj_summary_word(out + at, end - at, index)) {
            if (end < k) /* not the last word: not our line */
                good = 0;
            break;
        }
        if (end == k && !whole) /* the last word may be cut (a number cut short is another number) */
            break;
        good = end;
        ++index;
        at = end + 1; /* one space; a second one makes an empty word, which is not as it must be */
    }
    out[good] = 0;
    return good;
}

/* ---- per-session log names ------------------------------------------------------------------------------------------ */

/* The service names a session's logs "<kind>-<N>.log" (capture-, decoder-, hwvideo-, nbt_decoder-, carplay-).
 * For such a name: the length of "<kind>-", and *session = N. 0 for any other name (window.log, knob.log, ...). */
static size_t nj_session_log(const char* name, unsigned* session)
{
    const char* dash = strrchr(name, '-');
    const char* p;
    unsigned v = 0;
    if (!dash || dash == name)
        return 0;
    p = dash + 1;
    if (*p < '0' || *p > '9')
        return 0;
    while (*p >= '0' && *p <= '9')
        v = v * 10 + (unsigned)(*p++ - '0');
    if (strcmp(p, ".log"))
        return 0;
    *session = v;
    return (size_t)(dash - name) + 1;
}

/* 1 when a log of session log_session is older than the last two sessions before the one that starts now */
static int nj_old_session(unsigned log_session, unsigned now_session)
{
    return now_session >= 3 && log_session <= now_session - 3;
}

#endif
