/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Valentin Radu. GNU GPL version 3 with the additional permission in NOTICE.md (GPLv3 parts). */

/* decoding on the car's hardware decoder (--hw) */
#ifndef DECODER_HW_H
#define DECODER_HW_H

#include <stdint.h>
#include <libavcodec/avcodec.h>
#include <libavcodec/vdpau.h>
#include "apps/decoder/car.h"

enum { BSP_SIZE = 0x600 };   /* the picture description handed to VideoDecode; the library reads up to 0x4e8 */

struct hw_decoder {
    int active;                       /* this stream is decoded by the car */
    int failed;                       /* not for this program any more: the CPU path */
    int reconf_first;                 /* log the first picture decoded after an in-place stream reconfigure */
    AVVDPAUContext* ctx;
    void* surf[HW_HANDLES + 1];       /* the car's surface for each handle, 0 = none yet */
    void* table[2 * (HW_HANDLES + 1)];/* reference table for VideoDecode: row = handle */
    int in_use[HW_HANDLES + 1];
    uint8_t token[HW_HANDLES + 1];
    uint8_t bsp[BSP_SIZE];
    unsigned long pictures, errors, in_a_row;
    int64_t pts;
};

extern struct hw_decoder g_hw;
VdpStatus hw_render(VdpDecoder decoder, VdpVideoSurface target, VdpPictureInfo const* info, uint32_t count,
                    VdpBitstreamBuffer const* buffers);
enum AVPixelFormat hw_get_format(AVCodecContext* avctx, const enum AVPixelFormat* formats);

#endif
