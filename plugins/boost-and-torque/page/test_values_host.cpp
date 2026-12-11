// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// exercise display selection with fake RAM records and monotonic time
#include "plugins/boost-and-torque/page/files.hpp"
#include "plugins/boost-and-torque/page/test_records.hpp"
#include <stdlib.h>

namespace {
using namespace page_test;

void examples() {
    const Display reading = display(boost_sample, torque_sample);
    expect(reading.dials[boost], 55011, "0.53");
    expect(reading.dials[torque], 55024, "387");
    expect(display("0 50000 12800 50000 25600\n", "").dials[boost], 55000, "0.00");
    expect(display("3 50000 23040 50000 25600\n", "").dials[boost], 55016, "0.80");
    const Display negative = display("0 50000 4864 50000 25600\n", "0 50000 -12\n");
    expect(negative.dials[boost], 55000, "-0.62");
    expect(negative.dials[torque], 55000, "-12");
    const Display clamped = display("0 50000 65535 50000 0\n", "0 50000 2147483647\n");
    expect(clamped.dials[boost], 55040, "5.12");
    expect(clamped.dials[torque], 55040, "2147483647");
    expect(display("", "0 50000 -2147483648\n").dials[torque], 55000, "-2147483648");
    expect(display("", "0 50000 8\n").dials[torque], 55001, "8");
    expect(display(" 0\t50000 13120 50000 25600 \r\n", "").dials[boost], 55001, "0.03");
    const Display wide = display("18446744073709551615 50000 19584 50000 25600\n", "18446744073709551615 50000 387\n");
    expect(wide.dials[boost], 55011, "0.53");
    expect(wide.dials[torque], 55024, "387");
}

void freshness() {
    Display reading = display("1 48000 19584 35000 25600\n", "0 48000 387\n");
    expect(reading.dials[boost], 55011, "0.53");
    expect(reading.dials[torque], 55024, "387");
    reading = display(boost_sample, torque_sample, now_ms + 2001);
    expect(reading.dials[boost], 55000, "--");
    expect(reading.dials[torque], 55000, "--");
    const char* expired_boost[] = {
        "1 47999 19584 50000 25600\n", "1 50000 19584 34999 25600\n",
        "1 50001 19584 50000 25600\n", "1 50000 19584 50001 25600\n"
    };
    for (unsigned i = 0; i < sizeof expired_boost / sizeof expired_boost[0]; ++i) {
        reading = display(expired_boost[i], torque_sample);
        expect(reading.dials[boost], 55000, "--");
        expect(reading.dials[torque], 55024, "387");
    }
    reading = display(boost_sample, "3 50001 387\n");
    expect(reading.dials[boost], 55011, "0.53");
    expect(reading.dials[torque], 55000, "--");
    expect(display("", "4294967295 18446744073709551615 0\n", ~uint64_t(0)).dials[torque], 55000, "0");
}

void malformed() {
    const char* bad_boost[] = {
        "", "1 50000 19584 50000 25600", "1 50000 19584 50000\n", "1 50000 19584 50000 25600 0\n",
        "1 50000 65536 50000 0\n", "1 50000 19584 50000 65536\n", "1 50000 -1 50000 0\n",
        "1 50000 19584 50000 25600\n\n", "18446744073709551616 50000 19584 50000 25600\n"
    };
    for (unsigned i = 0; i < sizeof bad_boost / sizeof bad_boost[0]; ++i) {
        const Display reading = display(bad_boost[i], torque_sample);
        expect(reading.dials[boost], 55000, "--");
        expect(reading.dials[torque], 55024, "387");
    }
    const char* bad_torque[] = {
        "", "1 50000 387", "1 50000 \n", "1 50000-12\n", "1 50000 387 extra\n", "-1 50000 0\n",
        "18446744073709551616 50000 0\n", "1 50000 2147483648\n", "1 50000 -2147483649\n",
        "1 18446744073709551616 0\n", "1 50000 3.87\n", "1 50000 387\n0"
    };
    for (unsigned i = 0; i < sizeof bad_torque / sizeof bad_torque[0]; ++i) {
        const Display reading = display(boost_sample, bad_torque[i]);
        expect(reading.dials[boost], 55011, "0.53");
        expect(reading.dials[torque], 55000, "--");
    }
    Line embedded_nul = line("1 50000 387\nX");
    embedded_nul.bytes[12] = '\0';
    expect(torque_dial(embedded_nul, now_ms), 55000, "--");
}

void read_inputs() {
    char path[] = "page-input-XXXXXX";
    const int fd = mkstemp(path);
    assert(fd >= 0);
    assert(write(fd, "3\n", 2) == 2 && close(fd) == 0);
    Line input;
    page_files::read_line(path, input);
    assert(input.size == 2 && speed_period(input) == 100);
    assert(unlink(path) == 0 && mkfifo(path, 0600) == 0);
    page_files::read_line(path, input);
    assert(input.size == 0 && speed_period(input) == normal_period_ms);
    assert(unlink(path) == 0 && mkdir(path, 0700) == 0);
    page_files::read_line(path, input);
    assert(input.size == 0 && rmdir(path) == 0);
}

void speed_and_want() {
    assert(speed_period(line("1\n")) == 250);
    assert(speed_period(line("2\n")) == 150);
    assert(speed_period(line("3\n")) == 100);
    const char* invalid[] = {"", "1", "3\r\n", "03\n", " 3\n", "3\n\n", "4\n", "fast\n"};
    for (unsigned i = 0; i < sizeof invalid / sizeof invalid[0]; ++i) {
        assert(speed_period(line(invalid[i])) == 150);
    }
    char want[32];
    assert(want_line(want, sizeof want, now_ms, speed_period(line("1\n"))) == 10);
    assert(strcmp(want, "50000 250\n") == 0);
    want_line(want, sizeof want, ~uint64_t(0), speed_period(line("3\n")));
    assert(strcmp(want, "18446744073709551615 100\n") == 0);
}
}

int main() {
    examples();
    freshness();
    malformed();
    read_inputs();
    speed_and_want();
    puts("ALL OK");
}
