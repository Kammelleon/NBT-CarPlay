// SPDX-License-Identifier: GPL-3.0-only
// host checks for failures before loading, refunds and boot limits

static void refund(void)
{
    char path[128], id[SLOT_ID_SIZE];
    writeSlot('a', SLOT_STATE, "- 1 1 0\n");
    cold('a');
    assert(loadedId(id) == 'a');
    struct SlotRecord state = checkState('a', 1, 2, 0);
    assert(!slotRefund(&state, "1-0"));
    assert(slotRefund(&state, id));
    assert(!slotRefund(&state, id));
    slotPath(path, 'a', SLOT_STATE);
    assert(writeState(path, &state));
    checkState('a', 1, 1, 0);
    keyOff('a');
    cold('a');
    checkState('a', 1, 2, 0);
    cold(0);
}

static void unreadable(void)
{
    writeSlot('a', SLOT_STATE, "- 1 0 0\n");
    failOpen = RT "slot-a/" SLOT_STATE;
    cold(0);
    failOpen = 0;
    checkState('a', 1, 0, 0);
}

static void unwritable(void)
{
    failOpen = RT "slot-a/" SLOT_STATE ".tmp";
    assert(pluginAppInfo.create(&appMarker, "test", 0, 0) == 0);
    assert(links == 1 && unlinks == 1 && opens == 0 && creates == 0);
    assert(!has('a', SLOT_STATE) && !exists(RAM3_LOADED));
    char text[48];
    assert(matches(text, readSmall(RAM3_SLOT_INFO, text, sizeof(text)), "running=none\nselected=a\n"));
}

static void usbDisabled(void)
{
    assert(writeSmall(USB0_DISABLE, "", 0));
    boot(0, 0);
    assert(!exists(RAM3_LOADED) && !has('a', SLOT_STATE));
}

static void checkLimit(int bProven, int keyoff, const char *order)
{
    reset();
    writeSlot('a', MAIN, "");
    writeSlot('b', MAIN, "");
    writeSlot('a', SLOT_STATE, "- 1 0 0\n");
    if (bProven) writeSlot('b', SLOT_STATE, "- 1 0 0\n");
    for (const char *p = order; *p; ++p) {
        cold(*p);
        if (keyoff) keyOff(*p);
    }
    cold(0);
}

static void bothProven(void) { checkLimit(1, 0, "aabb"); }
static void bothProvenKeyoff(void) { checkLimit(1, 1, "aaabbb"); }
static void mixed(void) { checkLimit(0, 0, "aab"); }
static void mixedKeyoff(void) { checkLimit(0, 1, "aaabb"); }
