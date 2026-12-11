/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Valentin Radu. GNU GPL version 3 with the additional permission in NOTICE.md (GPLv3 parts). */

/* the command line */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "apps/decoder/options.h"

struct decoder_options g_opt = {0, 0, 1280, 480, 30, 0, 5000, 50, 0, 0, 0};

/* rows of a decoded picture that are shown */
int shown_rows(int height) { return g_opt.rows && height > g_opt.rows ? g_opt.rows : height; }

int options_usage(void)
{
    fprintf(stderr,
            "usage: nbt_decoder --input FIFO [--ready FILE] [--size WxH] [--fps 30|60] [--rows N] [--hw] [--hw-scale]\n"
            "       nbt_decoder --bench FILE\n");
    return 2;
}

/* the options into g_opt; options_usage()'s result for a wrong one, else 0 */
int decoder_parse_options(int argc, char** argv)
{
    for (int i = 1; i < argc; ++i) {
        const char* a = argv[i];
        const char* value = i + 1 < argc ? argv[i + 1] : 0;
        if (!strcmp(a, "--input") && value)
            g_opt.input = argv[++i];
        else if (!strcmp(a, "--ready") && value)
            g_opt.ready = argv[++i];
        else if (!strcmp(a, "--bench") && value) {
            g_opt.input = argv[++i];
            g_opt.bench = 1;
        } else if (!strcmp(a, "--size") && value) {
            if (sscanf(argv[++i], "%dx%d", &g_opt.width, &g_opt.height) != 2 || g_opt.width <= 0 || g_opt.height <= 0)
                return options_usage();
        } else if (!strcmp(a, "--hw")) {
            g_opt.hw = 1;
        } else if (!strcmp(a, "--hw-scale")) {
            g_opt.hwscale = 1;
        } else if (!strcmp(a, "--rows") && value) {
            g_opt.rows = atoi(argv[++i]);
            if (g_opt.rows < 2)
                return options_usage();
        } else if (!strcmp(a, "--fps") && value) {
            g_opt.fps = atoi(argv[++i]);
            if (g_opt.fps != 30 && g_opt.fps != 60)
                return options_usage();
        } else
            return options_usage();
    }
    return 0;
}
