// SPDX-License-Identifier: GPL-3.0-only
// slot selection, strike accounting and ignition forgiveness

#define MAIN "libNbtAndroidAutoMain.so"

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

static int readState(const char *path, struct SlotRecord *state)
{
    char text[SLOT_TEXT_SIZE + 1];
    return slotRecordParse(text, readSmall(path, text, sizeof(text)), state);
}

static int writeState(const char *path, const struct SlotRecord *state)
{
    char text[SLOT_TEXT_SIZE];
    slotRecordText(text, state);
    return writeFile(path, text, 1);
}

static int eligible(char slot, struct SlotRecord *state)
{
    char path[128], keyoff[SLOT_ID_SIZE + 2];
    int mark;
    slotPath(path, slot, SLOT_INSTALLING);
    if (exists(path)) return 0;
    slotPath(path, slot, MAIN);
    if (!exists(path)) return 0;
    /* an empty mark is the veto of an installer or an older loader, one with an id is this loader's */
    slotPath(path, slot, SLOT_MARK);
    mark = readSmall(path, keyoff, sizeof(keyoff));
    if (mark <= 0 && exists(path)) return 0;
    slotPath(path, slot, SLOT_STATE);
    if (!readState(path, state)) {
        if (exists(path)) return 0;
        put(state->id, "-");
        state->proven = state->strikes = state->spent = 0;
    }
    slotOlderProof(state, mark > 0);
    if (state->strikes && !state->spent) {
        slotPath(path, slot, SLOT_KEYOFF);
        slotForgiveKeyoff(state, keyoff, readSmall(path, keyoff, sizeof(keyoff)));
    }
    return slotHasRoom(state);
}

static int writeMark(char slot, const char *id)
{
    char path[128], text[SLOT_ID_SIZE + 1];
    put(put(text, id), "\n");
    slotPath(path, slot, SLOT_MARK);
    return writeFile(path, text, 1);
}

/* iDrive started again in this boot: a certain crash, charged once even after the attempt's proof */
static void chargeRestart(void)
{
    char path[128], mark[128], record[SLOT_LOADED_SIZE], id[SLOT_ID_SIZE];
    struct SlotRecord state;
    char slot = slotLoadedParse(record, readSmall(RAM3_LOADED, record, sizeof(record)), id);
    if (!slot) return;
    slotPath(path, slot, SLOT_KEYOFF);
    int pending = unlink(path) == 0;
    slotPath(path, slot, SLOT_STATE);
    slotPath(mark, slot, SLOT_MARK);
    if (readState(path, &state) && slotIdEqual(state.id, id) && (state.strikes == 0 || !exists(mark))) {
        int older = state.strikes != 0;
        state.proven = 1;
        state.strikes = state.spent = 0;
        if ((!older || writeState(path, &state)) && writeMark(slot, id)) {
            state.strikes = 1;
            if (writeState(path, &state)) pending = 0;
        }
    }
    if (pending) syncName(path);
}

static int sameRecord(const struct SlotRecord *a, const struct SlotRecord *b)
{
    return a->proven == b->proven && a->strikes == b->strikes && a->spent == b->spent;
}

static int startAttempt(char slot, struct SlotRecord *state)
{
    char path[128], record[SLOT_LOADED_SIZE], *p;
    struct SlotRecord disk;
    /* a proof or forgiveness that eligible() found stays even if a later write fails */
    slotPath(path, slot, SLOT_STATE);
    if (readState(path, &disk) && !sameRecord(&disk, state) && !writeState(path, state)) return 0;
    p = decimal(state->id, (unsigned long)time(0));
    *p++ = '-';
    p = decimal(p, (unsigned long)getpid());
    *p = 0;
    ++state->strikes;
    slotPath(path, slot, SLOT_STATE);
    if (!writeMark(slot, state->id) || !writeState(path, state)) return 0;
    slotPath(path, slot, SLOT_KEYOFF);
    if (unlink(path) != 0 && exists(path)) return 0;
    record[0] = slot;
    record[1] = ' ';
    put(put(record + 2, state->id), "\n");
    return writeSmall(RAM3_LOADED, record, 0);
}
