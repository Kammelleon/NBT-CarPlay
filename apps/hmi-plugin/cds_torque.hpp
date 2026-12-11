// SPDX-License-Identifier: GPL-3.0-only
// torque event parsing and RAM record formatting
#ifndef HMI_PLUGIN_CDS_TORQUE_HPP
#define HMI_PLUGIN_CDS_TORQUE_HPP
#include <limits.h>
#include <stdio.h>

namespace hmi_plugin {
template<class Char>
inline void skipTorqueSpace(const Char*& text) {
    while (*text == ' ' || *text == '\t' || *text == '\r' || *text == '\n')
        ++text;
}

template<class Char>
inline bool parseTorque(const Char* text, int& nm) {
    if (!text)
        return false;
    skipTorqueSpace(text);
    if (*text++ != '{')
        return false;
    skipTorqueSpace(text);
    for (const char* key = "\"torque\""; *key; ++key)
        if (*text++ != *key)
            return false;
    skipTorqueSpace(text);
    if (*text++ != ':')
        return false;
    skipTorqueSpace(text);
    const bool negative = *text == '-';
    if (negative)
        ++text;
    if (*text < '0' || *text > '9')
        return false;
    if (*text == '0' && text[1] >= '0' && text[1] <= '9')
        return false;
    const unsigned limit = negative ? 0u - static_cast<unsigned>(INT_MIN) : INT_MAX;
    unsigned magnitude = 0;
    do {
        const unsigned digit = *text++ - '0';
        if (magnitude > (limit - digit) / 10)
            return false;
        magnitude = magnitude * 10 + digit;
    } while (*text >= '0' && *text <= '9');
    skipTorqueSpace(text);
    if (*text++ != '}')
        return false;
    skipTorqueSpace(text);
    if (*text)
        return false;
    if (negative && magnitude == limit)
        nm = INT_MIN;
    else
        nm = negative ? -static_cast<int>(magnitude) : static_cast<int>(magnitude);
    return true;
}

inline int formatTorqueLine(char* line, size_t size, unsigned long long seq, long long sampleMs, int nm) {
    return snprintf(line, size, "%llu %lld %d\n", seq, sampleMs, nm);
}
}
#endif
