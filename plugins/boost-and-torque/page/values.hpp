// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// parse RAM samples and select the dial models
#ifndef PLUGINS_BOOST_AND_TORQUE_PAGE_VALUES_HPP
#define PLUGINS_BOOST_AND_TORQUE_PAGE_VALUES_HPP

#include "plugins/boost-and-torque/page/fields.hpp"
#include <stdint.h>
#include <stdio.h>
#include <string.h>

namespace page_values {
const unsigned live_limit_ms = 2000;
const unsigned normal_period_ms = 150;
const unsigned ambient_limit_ms = 15000;
const unsigned first_image = 55000;
enum DialId { boost, torque, dial_count };

inline unsigned speed_period(const Line& line) {
    if (line.size == 2 && line.bytes[1] == '\n') {
        if (line.bytes[0] == '1') return 250;
        if (line.bytes[0] == '3') return 100;
    }
    return normal_period_ms;
}

inline int want_line(char* line, size_t size, uint64_t now_ms, unsigned period_ms) {
    return snprintf(line, size, "%llu %u\n", static_cast<unsigned long long>(now_ms), period_ms);
}

struct Dial {
    unsigned image;
    char text[16];
};

struct Display {
    Dial dials[dial_count];
};

struct Changes {
    bool images[dial_count];
    bool texts[dial_count];
};

inline bool fresh(uint64_t now_ms, uint64_t sample_ms, unsigned limit_ms) {
    return sample_ms <= now_ms && now_ms - sample_ms <= limit_ms;
}

inline unsigned image_for(int value, int step) {
    if (value <= 0) return first_image;
    if (value >= 40 * step) return first_image + 40;
    return first_image + unsigned((value + step / 2) / step);
}

inline Dial boost_dial(const Line& line, uint64_t now_ms) {
    Dial dial = {first_image, "--"};
    Fields fields(line);
    uint64_t seq, live_ms, live, ambient_ms, ambient;
    fields.separator();
    if (fields.number(seq) && fields.separator() &&
        fields.number(live_ms) && fields.separator() && fields.number(live, UINT16_MAX) && fields.separator() &&
        fields.number(ambient_ms) && fields.separator() && fields.number(ambient, UINT16_MAX) && fields.complete() &&
        fresh(now_ms, live_ms, live_limit_ms) && fresh(now_ms, ambient_ms, ambient_limit_ms)) {
        const int boost_mbar = ((2 * int(live) - int(ambient)) * 10) / 256;
        const int magnitude_mbar = boost_mbar < 0 ? -boost_mbar : boost_mbar;
        const int hundredths_bar = (magnitude_mbar + 5) / 10;
        dial.image = image_for(boost_mbar, 50);
        snprintf(dial.text, sizeof dial.text, "%s%d.%02d",
                 boost_mbar < 0 && hundredths_bar ? "-" : "", hundredths_bar / 100, hundredths_bar % 100);
    }
    return dial;
}

inline Dial torque_dial(const Line& line, uint64_t now_ms) {
    Dial dial = {first_image, "--"};
    Fields fields(line);
    uint64_t seq, sample_ms;
    int torque_nm;
    fields.separator();
    if (fields.number(seq) && fields.separator() && fields.number(sample_ms) && fields.separator() &&
        fields.integer(torque_nm) && fields.complete() && fresh(now_ms, sample_ms, live_limit_ms)) {
        dial.image = image_for(torque_nm, 16);
        snprintf(dial.text, sizeof dial.text, "%d", torque_nm);
    }
    return dial;
}

inline Display select(const Line& boost_line, const Line& torque_line, uint64_t now_ms) {
    const Display display = {{boost_dial(boost_line, now_ms), torque_dial(torque_line, now_ms)}};
    return display;
}

}
#endif
