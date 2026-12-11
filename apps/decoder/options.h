/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Valentin Radu. GNU GPL version 3 with the additional permission in NOTICE.md (GPLv3 parts). */

/* the command line */
#ifndef DECODER_OPTIONS_H
#define DECODER_OPTIONS_H

struct decoder_options {
    const char* input;
    const char* ready;
    int width, height, fps, bench;
    long stale_ms, repeat_ms;
    int rows;   /* 0 = the whole picture */
    int hw;     /* --hw */
    int hwscale; /* --hw-scale: stream buffers of the whole coded height with --hw and --rows */
};

extern struct decoder_options g_opt;
int shown_rows(int height);
int options_usage(void);
int decoder_parse_options(int argc, char** argv);

#endif
