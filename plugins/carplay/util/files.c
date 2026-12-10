/* SPDX-License-Identifier: GPL-3.0-only
 * nbt_carplay: small files, the state directory and flag files. */

/* Copyright (C) 2026 Valentin Radu */
#include <stdio.h>
#include <sys/stat.h>
#include <unistd.h>
#include "plugins/carplay/carplay.h"
#include "plugins/carplay/util/util.h"
#include "plugins/carplay/util/log_state.h"

int file_read(const char* path, void* buf, unsigned size)
{
    FILE* f = fopen(path, "rb");
    size_t n;
    if (!f)
        return -1;
    n = fread(buf, 1, size, f);
    fclose(f);
    return (int)n;
}

int file_write(const char* path, const void* data, unsigned n)
{
    char tmp[300];
    FILE* f;
    snprintf(tmp, sizeof(tmp), "%s.tmp", path);
    f = fopen(tmp, "wb");
    if (!f)
        return -1;
    if (fwrite(data, 1, n, f) != n) {
        fclose(f);
        unlink(tmp);
        return -1;
    }
    if (fclose(f) || rename(tmp, path)) {
        unlink(tmp);
        return -1;
    }
    return 0;
}

static void state_path(char* out, unsigned size, const char* name)
{
    snprintf(out, size, "%s/%s", g_opt.state_dir, name);
}

int state_read(const char* name, void* buf, unsigned size)
{
    char p[300];
    state_path(p, sizeof(p), name);
    return file_read(p, buf, size);
}

int state_write(const char* name, const void* data, unsigned n)
{
    char p[300];
    mkdir(g_opt.state_dir, 0700);
    state_path(p, sizeof(p), name);
    if (file_write(p, data, n)) {
        say("state: %s could not be written", p);
        return -1;
    }
    chmod(p, 0600);
    return 0;
}

void flag_set(const char* path, const char* text)
{
    FILE* f = fopen(path, "w");
    if (!f)
        return;
    if (text)
        fputs(text, f);
    fclose(f);
    chmod(path, 0644);
}

void flag_clear(const char* path)
{
    unlink(path);
}
