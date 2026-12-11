// SPDX-License-Identifier: GPL-3.0-only

// The time in front of every line the program prints to its log; see apps/knob/README.md, Log time stamp

#pragma once
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

extern bool g_stamp;
int stamped(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
