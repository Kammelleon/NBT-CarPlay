/* SPDX-License-Identifier: GPL-3.0-only
 * nbt_carplay: lockdown: property list requests and answers. */

/* Copyright (C) 2026 Valentin Radu */
#include <string.h>
#include "plugins/carplay/carplay.h"
#include "plugins/carplay/link/lockdown/lockdown.h"
#include "plugins/carplay/link/lockdown/session.h"

char g_answer[65536];

/* the value after <key>key</key>: a string, integer or data element's text, or "true" / "false" */
int plist_value(const char* xml, const char* key, char* out, unsigned size)
{
    char k[96];
    const char *p, *e;
    snprintf(k, sizeof(k), "<key>%s</key>", key);
    p = strstr(xml, k);
    if (!p)
        return 0;
    p += strlen(k);
    while (*p == ' ' || *p == '\n' || *p == '\t' || *p == '\r')
        ++p;
    if (!strncmp(p, "<true/>", 7) || !strncmp(p, "<false/>", 8)) {
        snprintf(out, size, "%s", p[1] == 't' ? "true" : "false");
        return 1;
    }
    p = strchr(p, '>');
    if (!p)
        return 0;
    ++p;
    e = strchr(p, '<');
    if (!e || (unsigned)(e - p) >= size)
        return 0;
    memcpy(out, p, (size_t)(e - p));
    out[e - p] = 0;
    return 1;
}

int lockdown_request(struct stream* s, const char* body)
{
    static char msg[16384];
    static const char head[] = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<!DOCTYPE plist PUBLIC \"-//Apple//DTD "
                               "PLIST 1.0//EN\" \"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">\n<plist "
                               "version=\"1.0\">\n<dict>\n<key>Label</key>\n<string>nbt</string>\n";
    unsigned char len[4];
    unsigned n;
    const long long began = ms_now();
    const int m = snprintf(msg + 4, sizeof(msg) - 4, "%s%s</dict>\n</plist>\n", head, body);
    if (m <= 0 || m >= (int)sizeof(msg) - 4)
        return -1;
    put32((unsigned char*)msg, (unsigned)m);
    if (stream_write(s, (const unsigned char*)msg, 4 + (unsigned)m) || stream_read(s, len, 4, 10000)) {
        say("lockdown: no answer (after %lld ms)", ms_now() - began);
        cp_fail(CP_R_LOCKDOWN_NO_ANSWER);
        return -1;
    }
    n = get32(len);
    if (n >= sizeof(g_answer) || stream_read(s, (unsigned char*)g_answer, n, 10000)) {
        say("lockdown: answer of %u bytes not read (after %lld ms)", n, ms_now() - began);
        cp_fail(CP_R_LOCKDOWN_NO_ANSWER);
        return -1;
    }
    g_answer[n] = 0;
    return 0;
}

int lockdown_error(char* e, unsigned size)
{
    if (!plist_value(g_answer, "Error", e, size))
        return 0;
    say("lockdown: error %s", e);
    return 1;
}
