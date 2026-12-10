/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Valentin Radu. GNU GPL version 3 with the additional permission in NOTICE.md (GPLv3 parts). */

/* the info box's state and its data files */
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include "apps/decoder/base.h"
#include "apps/decoder/panel.h"

struct panel_state g_panel;

int panel_read(const char* path, char* buf, size_t size)
{
    buf[0] = 0;
    const int fd = open(path, O_RDONLY);
    if (fd < 0)
        return 0;
    const ssize_t n = read(fd, buf, size - 1);
    close(fd);
    buf[n > 0 ? n : 0] = 0;
    return n > 0;
}

/* "key=value" line of nbt_knob's file */
int kombi_value(const char* text, const char* key, int* out)
{
    char k[24];
    snprintf(k, sizeof(k), "%s=", key);
    for (const char* p = text; (p = strstr(p, k)); ++p)
        if (p == text || p[-1] == '\n')
            return sscanf(p + strlen(k), "%d", out) == 1 && *out >= 0;
    return 0;
}

/* a number after "key": on the CDS line that starts with name */
int cds_value(const char* text, const char* name, const char* key, double* out)
{
    const size_t n = strlen(name);
    for (const char* line = text; line && *line; line = strchr(line, '\n') ? strchr(line, '\n') + 1 : 0) {
        if (strncmp(line, name, n) || line[n] != ' ')
            continue;
        const char* end = strchr(line, '\n');
        char k[40];
        snprintf(k, sizeof(k), "\"%s\":", key);
        const char* p = strstr(line, k);
        if (!p || (end && p > end))
            return 0;
        return sscanf(p + strlen(k), "%lf", out) == 1;
    }
    return 0;
}

/* the page and the info box itself at the start of a session */
void panel_files_at_start(void)
{
    /* the paged box starts on its first page, on its second with decoder.panelpage2 (the cluster's overlay
     * menu keeps "Vehicle" so) */
    if (access(RT_DIR "/decoder.panelpage2", F_OK) == 0)
        truncate_or_create_marker(PANEL_PAGE2_FILE);
    else
        unlink(PANEL_PAGE2_FILE);
    if (access(RT_DIR "/panel-at-start", F_OK) == 0)
        unlink(PANEL_OFF_FILE);
    else
        truncate_or_create_marker(PANEL_OFF_FILE);
}
