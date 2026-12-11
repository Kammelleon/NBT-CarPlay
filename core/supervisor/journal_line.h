/* SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0 */
/* journal lines: the rate limit and the line format (see apps/supervisor/README.md, Session journal) */
#ifndef NBT_JOURNAL_LINE_H
#define NBT_JOURNAL_LINE_H

#include <stddef.h>
#include <stdio.h>
#include <string.h>

#define NJ_PER_MINUTE 30    /* journal lines written in any 60 s, at most */
#define NJ_LINE 512         /* one journal line with its newline and the closing 0, at most */

/* anything but printable ASCII becomes '?': a journal line is one line of plain text whatever a child wrote */
static char nj_printable(char c)
{
    return c >= 0x20 && c <= 0x7e ? c : '?';
}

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

/* "<s>.<ms> <text>[ (+N lines not written)]\n" into out; the text is made printable and cut to fit.
 * Returns the line length, 0 when size is too small. */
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

#endif
