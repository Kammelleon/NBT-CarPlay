// SPDX-License-Identifier: GPL-3.0-only
// parsing of the ignition state reported by CDS
#include "apps/hmi-plugin/slot.hpp"
#include <ctype.h>
#include <string.h>

namespace hmi_plugin {
namespace {
const char* skipSpace(const char* text) {
    while (isspace((unsigned char)*text)) ++text;
    return text;
}

bool take(const char*& text, const char* token) {
    text = skipSpace(text);
    const size_t size = strlen(token);
    if (strncmp(text, token, size) != 0) return false;
    text += size;
    return true;
}

int accessoryValue(const char* text) {
    if (!take(text, "{") || !take(text, "\"keyPosition\"") || !take(text, ":") || !take(text, "{")) return -1;
    const char* const names[] = {"\"running\"", "\"starting\"", "\"accessory\""};
    unsigned fields = 0;
    int accessory = -1;
    for (unsigned i = 0; i < 3; ++i) {
        unsigned field = 0;
        while (field < 3 && !take(text, names[field])) ++field;
        if (field == 3 || (fields & (1u << field)) || !take(text, ":")) return -1;
        fields |= 1u << field;
        text = skipSpace(text);
        if (*text != '0' && *text != '1') return -1;
        if (field == 2) accessory = *text - '0';
        ++text;
        if (!take(text, i == 2 ? "}" : ",")) return -1;
    }
    return take(text, "}") && !*skipSpace(text) ? accessory : -1;
}
}

void slotKeyPosition(const char* text) { slotAccessory(accessoryValue(text)); }
}
