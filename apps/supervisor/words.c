/* a line read from a mode file: its end cut off, split into words */
#include <string.h>

#include "apps/supervisor/words.h"

/* split a line into at most max-1 space separated tokens in place (for the optional wal.args file) */
int words_split(char* s, char** v, int max)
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

/* a line read with fgets without the \n or \r at its end; returns its length */
size_t cut_line_end(char* line)
{
    size_t n = strlen(line);
    while (n && (line[n - 1] == '\n' || line[n - 1] == '\r'))
        line[--n] = 0;
    return n;
}
