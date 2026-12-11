// SPDX-License-Identifier: GPL-3.0-only
// host checks for the torque parser and RAM record
#include "apps/hmi-plugin/cds_torque.hpp"
#include <string.h>

namespace {
int failures;

void check(bool passed, const char* label) {
    if (!passed) {
        printf("FAIL %s\n", label);
        ++failures;
    }
}
}

int main() {
    const struct { const char* text; int nm; } valid[] = {
        {"{\"torque\":387}", 387},
        {"{\"torque\":-12}", -12},
        {" \t{ \"torque\" \r:\n -12 }\t", -12},
        {"{\"torque\":0}", 0},
        {"{\"torque\":-0}", 0},
        {"{\"torque\":2147483647}", INT_MAX},
        {"{\"torque\":-2147483648}", INT_MIN},
    };
    for (size_t i = 0; i < sizeof(valid) / sizeof(valid[0]); ++i) {
        int nm = 1;
        check(hmi_plugin::parseTorque(valid[i].text, nm) && nm == valid[i].nm, valid[i].text);
        unsigned short utf16[64];
        for (size_t j = 0; j <= strlen(valid[i].text); ++j)
            utf16[j] = valid[i].text[j];
        nm = 1;
        check(hmi_plugin::parseTorque(utf16, nm) && nm == valid[i].nm, "valid UTF-16 torque");
    }
    const char* const invalid[] = {
        "", "{}", "{\"other\":12}", "{\"torque\":}", "{\"torque\":-}", "{\"torque\":\"12\"}",
        "{\"torque\":+12}", "{\"torque\":012}", "{\"torque\":12.5}", "{\"torque\":1e2}",
        "{\"torque\":2147483648}", "{\"torque\":-2147483649}", "{\"torque\":9999999999999999999999999999}",
        "{\"torque\":12", "{\"torque\":12}junk", "{\"torque\":12,\"extra\":1}", "{\"torque\":12,\"torque\":13}",
    };
    for (size_t i = 0; i < sizeof(invalid) / sizeof(invalid[0]); ++i) {
        int nm = 42;
        check(!hmi_plugin::parseTorque(invalid[i], nm) && nm == 42, invalid[i]);
    }
    const unsigned short nonAscii[] = {'{','"','t','o','r','q','u','e','"',':',0xff11,'}',0};
    int nm = 0;
    check(!hmi_plugin::parseTorque(nonAscii, nm), "reject non-ASCII digit");

    char line[64];
    check(hmi_plugin::formatTorqueLine(line, sizeof(line), 1, 123456, -12) == 13 &&
          strcmp(line, "1 123456 -12\n") == 0, "negative torque record");
    check(hmi_plugin::formatTorqueLine(line, sizeof(line), ULLONG_MAX, LLONG_MAX, INT_MIN) == 53 &&
          strcmp(line, "18446744073709551615 9223372036854775807 -2147483648\n") == 0, "record field widths");
    if (failures)
        return 1;
    puts("ALL OK");
    return 0;
}
