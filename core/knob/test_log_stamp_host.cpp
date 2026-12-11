// SPDX-License-Identifier: GPL-3.0-only

// Host test for log_stamp.hpp: the time goes in front of every line and nowhere else

// g++ -Wall -Wextra -I. -o test_log_stamp_host core/knob/test_log_stamp_host.cpp core/knob/log_stamp.cpp &&
// ./test_log_stamp_host
#include "core/knob/log_stamp.hpp"
#include <string>

static int g_bad = 0;
static void check(bool ok, const char* what) {
    if (!ok) ++g_bad;
    fprintf(stderr, "%s  %s\n", ok ? "ok  " : "FAIL", what);
}

// what the calls between two reads wrote to stdout (stdout is a file here)
static std::string g_path;
static long g_from = 0;
static std::string written() {
    fflush(stdout);
    std::string s;
    if (FILE* f = fopen(g_path.c_str(), "rb")) {
        fseek(f, g_from, SEEK_SET);
        char b[4096];
        size_t n;
        while ((n = fread(b, 1, sizeof(b), f)) > 0) s.append(b, n);
        g_from = ftell(f);
        fclose(f);
    }
    return s;
}

// "ddddd.ddd " (ten characters, the seconds padded with spaces) at position at
static bool stampAt(const std::string& s, size_t at) {
    if (s.size() < at + 10) return false;
    for (int i = 0; i < 10; ++i) {
        const char c = s[at + i];
        if (i < 5) { if (c != ' ' && (c < '0' || c > '9')) return false; }
        else if (i == 5) { if (c != '.') return false; }
        else if (i < 9) { if (c < '0' || c > '9') return false; }
        else if (c != ' ') return false;
    }
    return s[at + 4] != ' ';   // at least one digit of seconds
}

// off and on: the return value and the text
static void testOnOff() {
    check(stamped("[Knob] ROTARY delta=%d\n", 1) == 22, "off: the return value is the length of the text");
    check(written() == "[Knob] ROTARY delta=1\n", "off: the text is unchanged");

    g_stamp = true;
    check(stamped("[Knob] ROTARY delta=%d\n", -1) == 23, "on: the return value is still the length of the text alone");
    std::string s = written();
    check(s.size() == 10 + 23 && stampAt(s, 0) && s.substr(10) == "[Knob] ROTARY delta=-1\n",
          "on: one line, the time in front");
}

// line ends: several calls for one line, an end inside an argument, several lines in one call
static void testLineEnds() {
    // one line built by several calls: the time once
    stamped("[Source] table:");
    for (int i = 0; i < 3; ++i) stamped(" %02x", i);
    stamped("%s\n", "");
    std::string s = written();
    check(stampAt(s, 0) && s.substr(10) == "[Source] table: 00 01 02\n",
          "a line built by five calls has the time once");

    // the line end comes from an argument, as in "[Wheel->AA] %s %s" with a line that ends in \n
    stamped("[Wheel->AA] %s %s", "key", "K 5 1\n");
    stamped("[Wheel->AA] %s %s", "key", "K 5 0\n");
    s = written();
    const size_t second = s.find('\n') + 1;
    check(stampAt(s, 0) && s.substr(10, second - 10) == "[Wheel->AA] key K 5 1\n" && stampAt(s, second)
          && s.substr(second + 10) == "[Wheel->AA] key K 5 0\n", "a line end inside an argument is seen");

    // two lines in one call: each gets the time; an empty line too
    stamped("a\n\nb\n");
    s = written();
    check(s.size() == 3 * 10 + 5 && stampAt(s, 0) && s[10] == 'a' && stampAt(s, 12) && s[22] == '\n' && stampAt(s, 23)
          && s.substr(33) == "b\n", "several lines in one call: the time in front of each");
}

// a long line, a zero byte, an empty text
static void testEdges() {
    // longer than the buffer on the stack (the --notify lines reach 2047 characters)
    std::string big(1900, 'x');
    check(stamped("%s\n", big.c_str()) == 1901, "a long line: the whole length is reported");
    std::string s = written();
    check(s.size() == 10 + 1901 && stampAt(s, 0) && s.substr(10, 1900) == big && s[s.size() - 1] == '\n',
          "a long line is written whole");

    // a zero byte in the text does not end it
    stamped("x%cy\n", 0);
    s = written();
    check(s.size() == 10 + 4 && s[11] == '\0' && s[12] == 'y', "a zero byte inside the text is kept");

    // nothing to print: nothing written, the next line still gets its time
    check(stamped("%s", "") == 0, "an empty text prints nothing");
    check(written().empty(), "an empty text: no time on its own");
    stamped("end\n");
    s = written();
    check(stampAt(s, 0) && s.substr(10) == "end\n", "the line after it has its time");
}

// the time does not go back and is the clock's
static void testClock() {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    stamped("t\n");
    const std::string s = written();
    const double shown = atof(s.substr(0, 9).c_str());
    const double real = (double)(t.tv_sec % 100000) + t.tv_nsec / 1e9;
    check(shown >= real - 0.002 && shown < real + 2.0, "the time is CLOCK_MONOTONIC, seconds below 100000");
}

int main(int argc, char** argv) {
    g_path = argc > 1 ? argv[1] : "test_log_stamp_host.out";
    if (!freopen(g_path.c_str(), "wb", stdout)) { fprintf(stderr, "cannot write %s\n", g_path.c_str()); return 2; }
    setvbuf(stdout, NULL, _IOLBF, 0);

    testOnOff();
    testLineEnds();
    testEdges();
    testClock();

    fprintf(stderr, g_bad ? "%d FAILED\n" : "ALL OK\n", g_bad);
    return g_bad ? 1 : 0;
}
