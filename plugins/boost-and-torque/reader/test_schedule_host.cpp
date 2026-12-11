// SPDX-License-Identifier: GPL-3.0-only
// pace the reads by the page's want record and the reader's options
#include "plugins/boost-and-torque/reader/files.hpp"
#include "plugins/boost-and-torque/reader/options.hpp"
#include "plugins/boost-and-torque/reader/test_check.hpp"
#include <stdlib.h>

namespace {
using namespace boost;
using reader_test::check;

void testWant() {
    char path[] = "out/want-XXXXXX";
    const int fd = mkstemp(path);
    check(fd >= 0, "want fixture opens");
    if (fd < 0) return;
    char line[32];
    check(write(fd, "3000 250\n", 9) == 9, "want fixture writes");
    size_t n = readWant(path, line);
    check(wantPeriod(line, n, 3000) == 250 && wantPeriod(line, n, 4999) == 250, "fresh want period");
    check(!wantPeriod(line, n, 5000), "stale want");
    check(!wantPeriod(line, n, 2999), "future-dated want");
    check(lseek(fd, 0, SEEK_SET) == 0 && write(fd, "3100 100\n", 9) == 9 && close(fd) == 0,
          "want fixture changes period");
    n = readWant(path, line);
    check(wantPeriod(line, n, 3100) == 100, "next read follows new period");
    check(wantPeriod(line, n, 3100, 200) == 200, "manual period override");
    check(unlink(path) == 0 && !wantPeriod(line, readWant(path, line), 3000), "missing want");
    const char* invalid[] = {"3000\n", "3000 150", "3000 150\n\n", "3000 99\n", "3000 1001\n",
                             "3000 429496729600\n", "3000 +150\n", "3000  150\n", "3000 150 1\n",
                             "9223372036854775808 150\n"};
    for (size_t i = 0; i < sizeof invalid / sizeof *invalid; ++i) {
        check(!wantPeriod(invalid[i], strlen(invalid[i]), 3000, 200), "invalid want gates even an override");
    }
    check(wantPeriod("3000 1000\n", 10, 3000) == 1000, "want accepts upper limit");
}

void testSlots() {
    Schedule schedule(1000, 200);
    check(!schedule.take(1000, false), "want gates initial send");
    check(schedule.take(1200, true) == kAmbient, "ambient is first");
    schedule.returned(kAmbient, 1200);
    check(!schedule.take(1201, true), "ambient and live sends are spaced");
    check(schedule.take(1700, true) == kLive && schedule.skipped() == 3, "skip missed live slots");
    schedule.returned(kLive, 1700);
    check(!schedule.take(1701, true) && !schedule.take(1800, true), "no catch-up burst");
    check(schedule.take(1900, true) == kLive, "next live slot follows the full period");
    check(schedule.take(11200, true) == kAmbient, "ambient is due after ten seconds");
}

void testSpeedChanges() {
    Schedule schedule(1000, 250);
    schedule.returned(kAmbient, 1000);
    check(!schedule.take(1100, true) && !schedule.take(1249, true) && schedule.take(1250, true) == kLive,
          "250 ms separates ambient return from live dispatch");
    schedule.returned(kLive, 1250);
    check(!schedule.take(1399, true), "slow period holds next live send");
    schedule.setPeriod(wantPeriod("1400 150\n", 9, 1400));
    check(schedule.take(1400, true) == kLive, "normal period advances next live slot");
    schedule.returned(kLive, 1400);
    schedule.setPeriod(wantPeriod("1400 100\n", 9, 1400));
    check(!schedule.take(1499, true) && schedule.take(1500, true) == kLive, "fast period and minimum spacing");
    schedule.returned(kLive, 1500);
    schedule.setPeriod(wantPeriod("1500 250\n", 9, 1500));
    check(!schedule.take(1749, true), "slow period postpones next live slot");
    const unsigned invalid = wantPeriod("1750 99\n", 8, 1750);
    check(!schedule.take(1750, invalid != 0) && schedule.take(1750, true) == kLive, "invalid period gates a due slot");
}

void testLateSends() {
    Schedule slow(0, 250);
    slow.returned(kAmbient, 0);
    check(slow.take(495, true) == kLive, "late live slot");
    slow.returned(kLive, 495);
    check(!slow.take(600, true) && !slow.take(744, true) && slow.take(745, true) == kLive,
          "late live return shifts earliest next dispatch");

    Schedule fast(0, 100);
    fast.returned(kAmbient, 0);
    check(fast.take(100, true) == kLive, "level 3 starts the live read");
    fast.returned(kLive, 180);
    check(!fast.take(200, true) && !fast.take(279, true) && fast.take(280, true) == kLive,
          "level 3 waits 100 ms after send returns");
}

void testPeriodRange() {
    char name[] = "nbt_boost", flag[] = "--period", top[] = "1000", over[] = "1001", under[] = "99";
    char* ok[] = {name, flag, top};
    char* high[] = {name, flag, over};
    char* low[] = {name, flag, under};
    Options options;
    check(parse(3, ok, options) && options.period_ms == 1000, "manual period up to 1000 ms");
    char idle[] = "--idle-exit", twenty[] = "20", zero[] = "0", once[] = "--once";
    char* stays[] = {name, idle, twenty};
    char* never[] = {name, idle, zero};
    char* single[] = {name, once, idle, twenty};
    Options auto_start;
    check(parse(3, stays, auto_start) && auto_start.idle_exit == 20 && !auto_start.seconds, "idle exit");
    check(!parse(3, never, options) && !parse(4, single, options), "idle exit needs a time and continuous mode");
    check(!parse(3, high, options) && !parse(3, low, options), "manual period outside 100..1000 ms");
    // at the longest period an ambient read still leaves the next slot to live pressure
    Schedule slow(0, 1000);
    check(slow.take(0, true) == kAmbient, "slowest period reads ambient first");
    slow.returned(kAmbient, 0);
    check(!slow.take(999, true) && slow.take(1000, true) == kLive, "slowest period reads live next");
}

void testVerbose() {
    char name[] = "nbt_boost", flag[] = "--verbose", once[] = "--once";
    char* args[] = {name, flag, once};
    Options continuous, one_shot;
    check(parse(2, args, continuous) && continuous.verbose && !continuous.once, "verbose continuous");
    check(parse(3, args, one_shot) && one_shot.verbose && one_shot.once, "verbose one-shot");
}
}

int main() {
    testWant();
    testSlots();
    testSpeedChanges();
    testLateSends();
    testVerbose();
    testPeriodRange();
    return reader_test::finish();
}
