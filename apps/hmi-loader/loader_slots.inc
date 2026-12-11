// SPDX-License-Identifier: GPL-3.0-only
// slot selection, ignition retries and attempt records for the loader

#define MAIN "libNbtAndroidAutoMain.so"
#define MARK "unproven"
#define ATTEMPT_SIZE 48

static void slotPath(char *out, char slot, const char *name)
{
    char *p = put(out, RT "slot-");
    *p++ = slot;
    *p++ = '/';
    put(p, name);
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

static int attemptValid(const char *text, int size)
{
    int i;
    if (size < 2 || size >= ATTEMPT_SIZE - 1 || text[size - 1] != '\n') return 0;
    for (i = 0; i < size - 1; ++i)
        if (!text[i] || text[i] == '\n' || text[i] == '\r') return 0;
    return 1;
}

static int claimRetry(char slot, const char *mark)
{
    char path[128], attempt[ATTEMPT_SIZE], keyoff[ATTEMPT_SIZE];
    if (!attemptValid(attempt, readSmall(mark, attempt, sizeof(attempt)))) return 0;
    slotPath(path, slot, "retry");
    if (exists(path)) return 0;
    slotPath(path, slot, "keyoff");
    if (!matches(keyoff, readSmall(path, keyoff, sizeof(keyoff)), attempt)) return 0;
    slotPath(path, slot, "retry");
    return writeFile(path, "", 1);
}

static int eligible(char slot)
{
    char path[128];
    slotPath(path, slot, MAIN);
    if (!exists(path)) return 0;
    slotPath(path, slot, "installing");
    if (exists(path)) return 0;
    slotPath(path, slot, MARK);
    return !exists(path) || claimRetry(slot, path);
}

static void restoreMark(void)
{
    char path[128], record[2 + ATTEMPT_SIZE];
    int size = readSmall(RAM3_LOADED, record, sizeof(record));
    if (size < 2 || (record[0] != 'a' && record[0] != 'b') || record[1] != ' ') return;
    if (!attemptValid(record + 2, size - 2)) return;
    slotPath(path, record[0], MARK);
    writeFile(path, record + 2, 1);
    slotPath(path, record[0], "keyoff");
    unlink(path);
}

static int startAttempt(char slot)
{
    char path[128], record[2 + ATTEMPT_SIZE], *p;
    record[0] = slot;
    record[1] = ' ';
    p = decimal(record + 2, (unsigned long)time(0));
    *p++ = '-';
    p = decimal(p, (unsigned long)getpid());
    *p++ = '\n';
    *p = 0;
    slotPath(path, slot, MARK);
    if (!writeFile(path, record + 2, 1)) return 0;
    slotPath(path, slot, "keyoff");
    unlink(path);
    return writeSmall(RAM3_LOADED, record, 0);
}
