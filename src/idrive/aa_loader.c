// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Valentin Radu
/* libNbtAndroidAuto.so: the small loader iDrive loads from Plugins/NbtAndroidAuto (user 2026-12-06).
 *
 * The plugin and everything it starts live in two slots, NbtAndroidAutoRT/slot-a and slot-b, each a complete set:
 * the real plugin libNbtAndroidAutoMain.so, its XML and texts, boot.sh and the programs. The file NbtAndroidAutoRT/slot
 * ("a" or "b") says which one to use. At each start of iDrive this loader:
 *   1. reads the stick: NbtAndroidAuto's command file on a USB stick (below), applied once per version of that file;
 *   2. loads nothing when NbtAndroidAutoRT/disabled is there;
 *   3. takes the selected slot when it is valid, else the other one when that is valid, else nothing. Valid: the real
 *      plugin is there and the slot has no "unproven" mark. The mark is set here before the real plugin is loaded and
 *      removed by it after 2 minutes of running (and by nbt_reset before a reboot of ours), so a slot whose start
 *      crashed iDrive or the head unit once is not started again (user 2026-12-06: "if it crashes, it is broken"). The
 *      installer sets it while it writes a slot, so a slot left half written is not started either. A fallback does
 *      not change the slot file: About shows it, and choosing a slot (About, the stick, the installer) clears its mark;
 *   4. links /fs/ram3/nbt-aa-slot to the slot (a process manager link, in RAM, as boot.sh's link for natp), which the
 *      manifest's XML, texts and images paths go through: BMW's PluginApp reads them in the real plugin's create();
 *   5. writes /fs/ram3/nbt-aa-slot-info (running=, selected=) for the installer and nbt_reset;
 *   6. loads the real plugin as iDrive loads plugins (dlopen RTLD_NOW | RTLD_LOCAL, libCoreFramework's
 *      DynamicLibrary::load) and passes create() and destroy() on to it.
 * When nothing is loaded, create() returns no app.
 *
 * The stick (user 2026-12-06): a file nbt-aa.txt at the root of a USB stick (/fs/usb0, where a stick appeared in the
 * car; /fs/usb1 for a second one), read only. Its first word: slot-a / slot-b (use that slot, its mark cleared),
 * disable (load nothing until the installer runs or the stick says normal), normal (not disabled, both marks cleared,
 * the slot kept). Each version of the file (its time and size) is applied once, recorded in NbtAndroidAutoRT/
 * stick-applied: a stick left in the car does not undo a later choice in About, and does not clear a mark at every
 * start. A stick that is mounted only after iDrive created the plugin counts at the next start. CAR-INPUT(usb-stick):
 * whether the car has mounted it by then (docs/CAR_INPUTS.md).
 *
 * Built without any library (no NEEDED entry, no start files, scripts/build_qnx.py): the functions below come from the
 * libc.so.3 iDrive itself runs on, which the real plugin's version does not change. No constructors, no allocation,
 * no errno; C only. Every other function is local.
 */
#include <stdio.h>
#include <fcntl.h>
#include <unistd.h>
#include <dlfcn.h>
#include <sys/stat.h>
#include <sys/pathmgr.h>

#define RT "/var/opt/hmi/data/rw/NbtAndroidAutoRT/"
#define LINK "/fs/ram3/nbt-aa-slot"
#define INFO "/fs/ram3/nbt-aa-slot-info"
#define MAIN "libNbtAndroidAutoMain.so"
#define MARK "unproven"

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
static int same(const char *a, const char *b) { while (*a && *a == *b) ++a, ++b; return *a == *b; }
static char *number(char *d, unsigned long v)
{
    char t[12]; int n = 0;
    do t[n++] = (char)('0' + v % 10); while (v /= 10);
    while (n) *d++ = t[--n];
    *d = 0;
    return d;
}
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
static void unmark(char slot) { char p[128]; slotPath(p, slot, MARK); unlink(p); }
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

static void apply(const char *word)
{
    if (same(word, "slot-a") || same(word, "slot-b")) {
        char slot = word[5];
        writeFile(RT "slot", slot == 'a' ? "a\n" : "b\n");
        unmark(slot);
    } else if (same(word, "disable")) {
        touch(RT "disabled");
    } else if (same(word, "normal")) {
        unlink(RT "disabled");
        unmark('a');
        unmark('b');
    }
}
static void stick(void)
{
    static const char *const files[] = { "/fs/usb0/nbt-aa.txt", "/fs/usb1/nbt-aa.txt" };
    unsigned f;
    for (f = 0; f < sizeof(files) / sizeof(files[0]); ++f) {
        struct stat st;
        char buf[64], word[16], seen[64], print[64], *p;
        int n, i = 0, w = 0;
        if (stat(files[f], &st) != 0) continue;
        n = readSmall(files[f], buf, sizeof(buf));
        if (n <= 0) continue;
        if (n >= 3 && (unsigned char)buf[0] == 0xEF && (unsigned char)buf[1] == 0xBB && (unsigned char)buf[2] == 0xBF)
            i = 3;                                                         /* Notepad's UTF-8 mark */
        while (i < n && (buf[i] == ' ' || buf[i] == '\t' || buf[i] == '\r' || buf[i] == '\n')) ++i;
        while (i < n && w < (int)sizeof(word) - 1 && buf[i] > ' ') {
            char c = buf[i++];
            word[w++] = c >= 'A' && c <= 'Z' ? (char)(c - 'A' + 'a') : c;
        }
        word[w] = 0;
        p = number(print, (unsigned long)st.st_mtime);                     /* this version of the file */
        *p++ = ' ';
        p = number(p, (unsigned long)st.st_size);
        *p++ = ' ';
        put(put(p, word), "\n");
        if (readSmall(RT "stick-applied", seen, sizeof(seen)) > 0 && same(seen, print)) return;
        apply(word);
        writeFile(RT "stick-applied", print);
        return;                                                            /* the first stick only */
    }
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
    stick();
    if (exists(RT "disabled")) { info(0, 0); return 0; }
    sel = selected();
    run = valid(sel) ? sel : valid(other(sel)) ? other(sel) : 0;
    info(run, sel);
    if (!run) return 0;
    slotPath(path, run, "");
    path[length(path) - 1] = 0;                                            /* the folder, without its slash */
    pathmgr_unlink(LINK);
    if (pathmgr_symlink(path, LINK) != 0) return 0;
    slotPath(path, run, MARK);
    touch(path);                                                           /* removed by the real plugin after 2 min */
    slotPath(path, run, MAIN);
    library = dlopen(path, RTLD_NOW | RTLD_LOCAL);
    if (!library) return 0;                                                /* the mark stays: the other slot next time */
    g_real = (const struct PluginAppInfo *)dlsym(library, "pluginAppInfo");
    if (!g_real || !g_real->create) { g_real = 0; return 0; }
    return g_real->create(dispatcher, name, parameters, configuration);
}

static void destroy(void *app)
{
    if (g_real && g_real->destroy) g_real->destroy(app);
}

const struct PluginAppInfo pluginAppInfo = { 1, 0, "NbtAndroidAuto", "NBT-Project", create, destroy };
