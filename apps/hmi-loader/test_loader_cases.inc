// SPDX-License-Identifier: GPL-3.0-only
// slot safety scenarios across head-unit and iDrive starts

static void clean(void)
{
    writeSlot('a', "keyoff", "old\n");
    boot('a', 0);
    char id[ATTEMPT_SIZE];
    recordId('a', id);
    assert(markMatches('a', id) && !has('a', "keyoff"));
}

static void proven(void)
{
    boot('a', 0);
    prove('a');
    cold('a');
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
    assert(has('a', "retry") && !has('a', "keyoff"));
}

static void retryOnce(void)
{
    startRetry();
    cold(0);
}

static void repeatedKeyOff(void)
{
    startRetry();
    keyOff('a');
    cold(0);
}

static void provenRetry(void)
{
    startRetry();
    keyOff('a');
    prove('a');
    assert(!has('a', "retry") && !has('a', "keyoff"));
    cold('a');
    keyOff('a');
    cold('a');
    assert(has('a', "retry"));
}

static void sameBoot(void)
{
    char id[ATTEMPT_SIZE], infoText[48];
    writeSlot('b', MAIN, "");
    boot('a', 0);
    recordId('a', id);
    keyOff('a');
    boot(0, 0);
    assert(markMatches('a', id) && !has('a', "keyoff"));
    prove('a');
    boot(0, 0);
    assert(markMatches('a', id));
    assert(matches(infoText, readSmall(RAM3_SLOT_INFO, infoText, sizeof(infoText)), "running=none\nselected=a\n"));
    cold('b');
}

static void repeatCreate(void) { boot('a', 1); }

static void installing(void)
{
    writeSlot('a', "installing", "");
    writeSlot('b', MAIN, "");
    boot('b', 0);
    assert(has('a', "installing") && !has('a', MARK));
}

static void legacy(void)
{
    writeSlot('a', MARK, "");
    writeSlot('a', "keyoff", "legacy\n");
    boot(0, 0);
}

static void unwritable(void)
{
    pid_t pid = fork();
    assert(pid >= 0);
    if (!pid) {
        failOpen = RT "slot-a/unproven.tmp";
        assert(pluginAppInfo.create(&appMarker, "test", 0, 0) == 0);
        assert(links == 1 && unlinks == 1 && opens == 0 && creates == 0);
        _exit(0);
    }
    int status;
    assert(waitpid(pid, &status, 0) == pid && WIFEXITED(status) && WEXITSTATUS(status) == 0);
    assert(!has('a', MARK) && !exists(RAM3_LOADED));
}

static void usbDisabled(void)
{
    assert(writeSmall(USB0_DISABLE, "", 0));
    boot(0, 0);
    assert(!exists(RAM3_LOADED) && !has('a', MARK));
}

static void worstCase(void)
{
    writeSlot('b', MAIN, "");
    const char order[] = "aabb";
    for (size_t i = 0; i < sizeof(order) - 1; ++i) {
        cold(order[i]);
        keyOff(order[i]);
    }
    cold(0);
    reset();
    writeSlot('a', MAIN, "");
    bothCrash();
}
