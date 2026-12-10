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
int parse_options(int argc, char** argv);

#endif
