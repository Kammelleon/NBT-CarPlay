/* SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0 */
/* the end of a session in the journal: wait status and summary text (see apps/supervisor/README.md, Session journal) */
#ifndef NBT_JOURNAL_END_H
#define NBT_JOURNAL_END_H

#include <stddef.h>
#include <stdio.h>
#include <string.h>

#define NJ_SUMMARY_TAIL 600 /* bytes read from the end of a session's log to find its "summary: " line */
#define NJ_SUMMARY_MAX 320  /* text taken from that line, with the closing 0 */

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

/* the text after "summary: " of the last summary line of nbt_carplay in tail, only when it has the expected words;
 * returns its length, 0 and out = "" otherwise (see apps/supervisor/README.md, Session journal) */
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

#endif
