/* the stream from the FIFO through FFmpeg to the display thread */
#ifndef DECODER_DECODE_H
#define DECODER_DECODE_H

#include <stddef.h>
#include <stdint.h>
#include <libavcodec/avcodec.h>

enum { INPUT_SIZE = 1 << 20, AU_SIZE = 1 << 20 };

void decoder_reset(void);
void decode_access_unit(uint8_t* data, size_t size);
void picture_out(const AVFrame* f);
extern uint8_t g_input[INPUT_SIZE];
extern size_t g_au_len;
extern int g_au_slices;
long feed_scan(size_t fill, size_t scan, long start);
void feed_end(size_t fill, long start);

#endif
