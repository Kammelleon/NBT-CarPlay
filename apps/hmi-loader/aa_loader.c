// SPDX-License-Identifier: GPL-3.0-only
// the iDrive loader for the real plugin in either slot

// Copyright (C) 2026 Valentin Radu

#include <stdio.h>
#include <fcntl.h>
#include <unistd.h>
#include <dlfcn.h>
#include <time.h>
#ifdef __QNXNTO__
#include <sys/pathmgr.h>
#endif
#include "core/contract/ram3_package.h"
#include "core/contract/slot_record.h"
#include "platform/small-file/small-file.h"

#ifndef RT
#define RT "/var/opt/hmi/data/rw/NbtAndroidAutoRT/"
#endif
#ifndef USB0_DISABLE
#define USB0_DISABLE "/fs/usb0/disable_aacp.txt"
#endif
#ifndef USB1_DISABLE
#define USB1_DISABLE "/fs/usb1/disable_aacp.txt"
#endif

struct PluginAppInfo {
    unsigned short major, minor;
    const char *name, *vendor;
    void *(*create)(void *, const char *, const void *, const void *);
    void (*destroy)(void *);
};

static const struct PluginAppInfo *g_real;

#include "apps/hmi-loader/loader_io.inc"
#include "apps/hmi-loader/loader_slots.inc"

static void info(char running, char sel)
{
    char text[48], *p = put(text, "running=");
    if (running) { *p++ = running; *p = 0; } else p = put(p, sel ? "none" : "disabled");
    p = put(p, "\nselected=");
    if (sel) { *p++ = sel; *p = 0; } else p = put(p, "none");
    put(p, "\n");
    writeFile(RAM3_SLOT_INFO, text, 0);
}

static void *create(void *dispatcher, const char *name, const void *parameters, const void *configuration)
{
    char path[128], sel, run;
    struct SlotRecord state;
    void *library, *app;
    if (exists(USB0_DISABLE) || exists(USB1_DISABLE) || exists(RT "disabled")) { info(0, 0); return 0; }
    if (g_real) return g_real->create(dispatcher, name, parameters, configuration);

    sel = selected();
    if (exists(RAM3_LOADED)) {
        discardCrashKeyoff();
        info(0, sel);
        return 0;
    }
    run = eligible(sel, &state) ? sel : eligible(other(sel), &state) ? other(sel) : 0;
    if (!run) { info(0, sel); return 0; }

    slotPath(path, run, "");
    path[length(path) - 1] = 0;
    pathmgr_unlink(RAM3_SLOT);
    if (pathmgr_symlink(path, RAM3_SLOT) != 0) { info(0, sel); return 0; }
    slotPath(path, run, SLOT_INSTALLING);
    if (exists(path) || !startAttempt(run, &state)) { info(0, sel); return 0; }

    info(run, sel);
    if (exists(path)) { info(0, sel); return 0; }
    slotPath(path, run, MAIN);
    library = dlopen(path, RTLD_NOW | RTLD_LOCAL);
    if (library) g_real = (const struct PluginAppInfo *)dlsym(library, "pluginAppInfo");
    if (!g_real || !g_real->create) { g_real = 0; info(0, sel); return 0; }
    app = g_real->create(dispatcher, name, parameters, configuration);
    if (!app) info(0, sel);
    return app;
}

static void destroy(void *app)
{
    if (g_real && g_real->destroy) g_real->destroy(app);
}

const struct PluginAppInfo pluginAppInfo = { 1, 0, "NbtAndroidAuto", "NBT-Project", create, destroy };
