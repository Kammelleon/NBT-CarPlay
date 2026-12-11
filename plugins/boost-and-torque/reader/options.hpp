// SPDX-License-Identifier: GPL-3.0-only
// command line options of the reader
#ifndef PLUGINS_BOOST_AND_TORQUE_READER_OPTIONS_HPP
#define PLUGINS_BOOST_AND_TORQUE_READER_OPTIONS_HPP

#include "plugins/boost-and-torque/reader/schedule.hpp"
#include <errno.h>
#include <stdlib.h>
#include <string.h>

namespace boost {

struct Options {
    bool once, verbose;
    unsigned period_ms, seconds, idle_exit, ecu;
    std::vector<unsigned> dids;

    Options() : once(false), verbose(false), period_ms(0), seconds(0), idle_exit(0), ecu(kEngine) {}
};

inline bool number(const char* text, int base, unsigned max, unsigned& value) {
    if (!text || !*text || *text == '+' || *text == '-' || *text <= ' ') return false;
    char* end;
    errno = 0;
    const unsigned long n = strtoul(text, &end, base);
    if (errno || *end || n > max) return false;
    value = n;
    return true;
}

inline bool parse(int argc, char** argv, Options& out) {
    bool continuous_option = false, override_ecu = false;
    for (int i = 1; i < argc; ++i) {
        const char* arg = argv[i];
        if (!strcmp(arg, "--once") && !out.once) {
            out.once = true;
        } else if (!strcmp(arg, "--verbose")) {
            out.verbose = true;
        } else if (!strcmp(arg, "--ecu")) {
            if (++i == argc || !number(argv[i], 16, 0xFF, out.ecu) || !out.ecu) return false;
            override_ecu = true;
        } else if (!strcmp(arg, "--period")) {
            if (++i == argc || !number(argv[i], 10, kMaxWantPeriodMs, out.period_ms)) return false;
            if (out.period_ms < kMinPeriodMs) return false;
            continuous_option = true;
        } else if (!strcmp(arg, "--seconds")) {
            if (++i == argc || !number(argv[i], 10, UINT_MAX, out.seconds)) return false;
            continuous_option = true;
        } else if (!strcmp(arg, "--idle-exit")) {
            if (++i == argc || !number(argv[i], 10, 3600, out.idle_exit) || !out.idle_exit) return false;
            continuous_option = true;
        } else {
            unsigned did;
            if (!out.once || !number(arg, 16, 0xFFFF, did)) return false;
            out.dids.push_back(did);
        }
    }
    if (!out.once) return !override_ecu;
    if (continuous_option) return false;
    if (out.dids.empty()) {
        out.dids.push_back(kAmbient);
        out.dids.push_back(kLive);
    }
    return true;
}

}

#endif
