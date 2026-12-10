// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Valentin Radu

/* libNbtAndroidAuto.so: loader that iDrive loads and that passes on to the real plugin in a slot, see README.md */
#include <stdio.h>
#include <fcntl.h>
#include <unistd.h>
#include <dlfcn.h>
#include <sys/pathmgr.h>
#include "core/contract/ram3_package.h"

#define RT "/var/opt/hmi/data/rw/NbtAndroidAutoRT/"
#define LINK RAM3_SLOT
#define INFO RAM3_SLOT_INFO
#define MAIN "libNbtAndroidAutoMain.so"
#define MARK "unproven"
#define STICK "disable_aacp.txt"

/* as aa_entry_plugin.cpp's PluginAppInfo (20 bytes): the symbol iDrive looks up */
struct PluginAppInfo {
    unsigned short major, minor;
    const char *name, *vendor;
    void *(*create)(void *, const char *, const void *, const void *);
    void (*destroy)(void *);
};

static const struct PluginAppInfo *g_real;

static int length(const char *s) { int n = 0; while (s[n]) ++n; return n; }
static char *put(char *d, const char *s) { while (*s) *d++ = *s++; *d = 0; return d; }
/* RT "slot-x/" name */
static void slotPath(char *out, char slot, const char *name)
{
    char *p = put(out, RT "slot-");
    *p++ = slot; *p++ = '/';
    put(p, name);
}
static int exists(const char *path) { return access(path, F_OK) == 0; }
static void touch(const char *path) { int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0644); if (fd >= 0) close(fd); }
static int readSmall(const char *path, char *buf, int size)
{
    int fd = open(path, O_RDONLY), n;
    if (fd < 0) return -1;
    n = read(fd, buf, size - 1);
    close(fd);
    if (n < 0) return -1;
    buf[n] = 0;
    return n;
}
/* replaced in one step: path.tmp, then rename */
static void writeFile(const char *path, const char *data)
{
    char tmp[128];
    int fd, n = length(data), ok;
    put(put(tmp, path), ".tmp");
    fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) return;
    ok = write(fd, data, n) == n;
    close(fd);
    if (ok) rename(tmp, path); else unlink(tmp);
}
static char other(char slot) { return slot == 'a' ? 'b' : 'a'; }
static char selected(void)
{
    char buf[16];
    int i, n = readSmall(RT "slot", buf, sizeof(buf));
    for (i = 0; i < n; ++i) {
        if (buf[i] == 'b' || buf[i] == 'B') return 'b';
        if (buf[i] == 'a' || buf[i] == 'A') return 'a';
    }
    return 'a';
}
static int valid(char slot)
{
    char p[128];
    slotPath(p, slot, MAIN);
    if (!exists(p)) return 0;
    slotPath(p, slot, MARK);
    return !exists(p);
}

static void info(char running, char sel)
{
    char text[48], *p = put(text, "running=");
    if (running) { *p++ = running; *p = 0; } else p = put(p, sel ? "none" : "disabled");
    p = put(p, "\nselected=");
    if (sel) { *p++ = sel; *p = 0; } else p = put(p, "none");
    put(p, "\n");
    writeFile(INFO, text);
}

static void *create(void *dispatcher, const char *name, const void *parameters, const void *configuration)
{
    char path[128], sel, run;
    void *library;
    if (exists("/fs/usb0/" STICK) || exists("/fs/usb1/" STICK) || exists(RT "disabled")) { info(0, 0); return 0; }
    sel = selected();
    run = valid(sel) ? sel : valid(other(sel)) ? other(sel) : 0;
    info(run, sel);
    if (!run) return 0;
    slotPath(path, run, "");
    path[length(path) - 1] = 0; /* the folder, without its slash */
    pathmgr_unlink(LINK);
    if (pathmgr_symlink(path, LINK) != 0) return 0;
    slotPath(path, run, MARK);
    touch(path); /* removed by the real plugin after 2 min */
    slotPath(path, run, MAIN);
    library = dlopen(path, RTLD_NOW | RTLD_LOCAL);
    if (!library) return 0; /* the mark stays: the other slot next time */
    g_real = (const struct PluginAppInfo *)dlsym(library, "pluginAppInfo");
    if (!g_real || !g_real->create) { g_real = 0; return 0; }
    return g_real->create(dispatcher, name, parameters, configuration);
}

static void destroy(void *app)
{
    if (g_real && g_real->destroy) g_real->destroy(app);
}

const struct PluginAppInfo pluginAppInfo = { 1, 0, "NbtAndroidAuto", "NBT-Project", create, destroy };
