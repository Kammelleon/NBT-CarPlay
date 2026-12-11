// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// exercise shown values, update retries and reader starts
#include "plugins/boost-and-torque/page/reader_start.hpp"
#include "plugins/boost-and-torque/page/shown.hpp"
#include "plugins/boost-and-torque/page/test_records.hpp"

namespace {
using namespace page_test;

void changes() {
    const Display before = display(boost_sample, torque_sample);
    const Display after = display("2 50000 19712 50000 25600\n", "3 50000 387\n");
    expect(after.dials[boost], 55011, "0.54");
    Shown shown;
    Changes changed = shown.compare(before);
    assert(changed.images[boost] && changed.texts[boost]);
    assert(changed.images[torque] && changed.texts[torque]);
    shown.accept(before, changed);
    changed = shown.compare(after);
    assert(!changed.images[boost] && changed.texts[boost]);
    assert(!changed.images[torque] && !changed.texts[torque]);
    const Display stale = display(boost_sample, "2 47999 387\n");
    expect(stale.dials[torque], 55000, "--");
    changed = shown.compare(stale);
    assert(!changed.images[boost] && !changed.texts[boost]);
    assert(changed.images[torque] && changed.texts[torque]);
    changed.texts[torque] = false;
    shown.accept(stale, changed);
    assert(strcmp(shown.text(torque), "387") == 0);
    changed = shown.compare(stale);
    assert(!changed.images[torque] && changed.texts[torque]);
    shown.accept(stale, changed);
    assert(strcmp(shown.text(torque), "--") == 0);
    changed = shown.compare(stale);
    assert(!changed.images[torque] && !changed.texts[torque]);
    changed = shown.compare(before);
    assert(!changed.images[boost] && !changed.texts[boost]);
    assert(changed.images[torque] && changed.texts[torque]);
    const Display boost_stale = display("1 47999 19584 50000 25600\n", torque_sample);
    shown.accept(before, changed);
    changed = shown.compare(boost_stale);
    assert(changed.images[boost] && changed.texts[boost]);
    assert(!changed.images[torque] && !changed.texts[torque]);
}

void retries() {
    const Display live = display(boost_sample, torque_sample);
    const Display other = display("2 50000 19712 50000 25600\n", "3 50000 400\n");
    const Display stale = display(boost_sample, "2 47999 387\n");
    Retries retries;
    Changes changed = Changes(), delivered = Changes();
    unsigned unconfirmed = 0;
    changed.texts[boost] = true;
    for (unsigned tick = 0; tick < 8; ++tick) {
        const Changes shown = retries.settle(live, changed, delivered, 8, unconfirmed);
        assert(!shown.texts[boost] && !shown.texts[torque] && !unconfirmed);
    }
    // the ninth failure of one value gives up on it; another model keeps its own count
    changed.texts[torque] = true;
    Changes shown = retries.settle(live, changed, delivered, 8, unconfirmed);
    assert(shown.texts[boost] && !shown.texts[torque] && unconfirmed == 1);
    // eight failures of one torque text, then a new wanted text: the new one gets its own eight retries
    changed.texts[boost] = false;
    for (unsigned tick = 0; tick < 7; ++tick)
        assert(!retries.settle(other, changed, delivered, 8, unconfirmed).texts[torque]);
    for (unsigned tick = 0; tick < 8; ++tick)
        assert(!retries.settle(stale, changed, delivered, 8, unconfirmed).texts[torque]);
    assert(unconfirmed == 1);
    delivered.texts[torque] = true;
    assert(retries.settle(stale, changed, delivered, 8, unconfirmed).texts[torque] && unconfirmed == 1);
    // a delivery clears the count
    delivered.texts[torque] = false;
    for (unsigned tick = 0; tick < 8; ++tick)
        assert(!retries.settle(stale, changed, delivered, 8, unconfirmed).texts[torque]);
    assert(retries.settle(stale, changed, delivered, 8, unconfirmed).texts[torque] && unconfirmed == 2);
}

void reader_start() {
    ReaderStart reader;
    assert(reader.due(false, 1000) && !reader.due(false, 5999) && reader.due(false, 6000));
    assert(!reader.due(false, 15999) && reader.due(false, 16000));
    // a value resets the pause; the reader is started again five seconds after the value went away
    assert(!reader.due(true, 20000) && !reader.due(false, 24999) && reader.due(false, 25000));
    assert(!reader.due(false, 29999) && reader.due(false, 30000));
    // the pause stops growing at 80 seconds
    uint64_t now = 30000;
    unsigned starts = 0;
    for (; now < 30000 + 600000; now += 250) starts += reader.due(false, now);
    assert(starts == 9);
    reader.focus();
    assert(reader.due(false, now));
}
}

int main() {
    reader_start();
    retries();
    changes();
    puts("ALL OK");
}
