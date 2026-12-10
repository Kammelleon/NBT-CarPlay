/* the stream from the FIFO through FFmpeg to the display thread */
#ifndef DECODER_DECODE_H
#define DECODER_DECODE_H

#include <stddef.h>
#include <stdint.h>
#include <libavcodec/avcodec.h>

void decoder_reset(void);
void decode(uint8_t* data, size_t size);
void picture_out(const AVFrame* f);
int read_session(int fd);

#endif
