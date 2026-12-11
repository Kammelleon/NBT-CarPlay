// SPDX-License-Identifier: GPL-3.0-only
// slot safety scenarios across head-unit and iDrive starts

static void clean(void)
{
    writeSlot('a', SLOT_KEYOFF, "old\n");
    boot('a', 0);
    char id[SLOT_ID_SIZE];
    struct SlotRecord state = checkState('a', 0, 1, 0);
    assert(loadedId(id) == 'a' && slotIdEqual(state.id, id) && !has('a', SLOT_KEYOFF));
}

static void proven(void)
{
    boot('a', 0);
    prove('a');
    cold('a');
    checkState('a', 1, 1, 0);
    cold('a');
    checkState('a', 1, 2, 0);
    prove('a');
    checkState('a', 1, 0, 0);
    cold('a');
    checkState('a', 1, 1, 0);
}

static void provenFallback(void)
{
    writeSlot('a', SLOT_STATE, "- 1 0 0\n");
    writeSlot('b', MAIN, "");
    cold('a');
    cold('a');
    struct SlotRecord before = checkState('a', 1, 2, 0);
    cold('b');
    struct SlotRecord after = checkState('a', 1, 2, 0);
    assert(slotIdEqual(before.id, after.id));
}

static void fallback(void)
{
    boot('a', 0);
    cold(0);
    writeSlot('b', MAIN, "");
    cold('b');
}

static void bothCrash(void)
{
    writeSlot('b', MAIN, "");
    boot('a', 0);
    cold('b');
    cold(0);
    cold(0);
}

static void startRetry(void)
{
    boot('a', 0);
    keyOff('a');
    cold('a');
    checkState('a', 0, 1, 1);
    assert(!has('a', SLOT_KEYOFF));
}

static void repeatedKeyOff(void)
{
    startRetry();
    keyOff('a');
    cold(0);
    checkState('a', 0, 1, 1);
}

static void provenRetry(void)
{
    startRetry();
    keyOff('a');
    prove('a');
    checkState('a', 1, 0, 0);
    assert(!has('a', SLOT_KEYOFF));
    cold('a');
    keyOff('a');
    cold('a');
    checkState('a', 1, 1, 1);
    keyOff('a');
    cold('a');
    checkState('a', 1, 2, 1);
    keyOff('a');
    cold(0);
}

static void sameBoot(void)
{
    char infoText[48];
    boot('a', 0);
    prove('a');
    struct SlotRecord before = checkState('a', 1, 0, 0);
    keyOff('a');
    boot(0, 0);
    struct SlotRecord after = checkState('a', 1, 1, 0);
    assert(slotIdEqual(before.id, after.id) && !has('a', SLOT_KEYOFF));
    boot(0, 0);
    checkState('a', 1, 1, 0);
    assert(matches(infoText, readSmall(RAM3_SLOT_INFO, infoText, sizeof(infoText)), "running=none\nselected=a\n"));
    cold('a');
    keyOff('a');
    boot(0, 0);
    checkState('a', 1, 2, 0);
    assert(!has('a', SLOT_KEYOFF));
    cold(0);
}

static void repeatCreate(void) { boot('a', 1); }

static void installing(void)
{
    writeSlot('a', SLOT_INSTALLING, "");
    writeSlot('b', MAIN, "");
    boot('b', 0);
    assert(has('a', SLOT_INSTALLING) && !has('a', SLOT_STATE));
}

static void legacy(void)
{
    writeSlot('a', SLOT_MARK, "");
    boot(0, 0);
    writeSlot('a', SLOT_MARK, "123-456\n");
    writeSlot('a', SLOT_KEYOFF, "123-456\n");
    cold(0);
    assert(!has('a', SLOT_STATE));
}

static void corrupt(void)
{
    const char *const records[] = {"", "x-y 1 0 0\n", "1-2 2 0 0\n", "1-2 1 3 0\n", "1-2 1 0 2\n",
                                   "1-2 1 0 0", "1-2 1 0 0\nmore\n"};
    char actual[64];
    for (size_t i = 0; i < sizeof(records) / sizeof(records[0]); ++i) {
        writeSlot('a', SLOT_STATE, records[i]);
        cold(0);
        assert(matches(actual, readSmall(RT "slot-a/" SLOT_STATE, actual, sizeof(actual)), records[i]));
    }
}
