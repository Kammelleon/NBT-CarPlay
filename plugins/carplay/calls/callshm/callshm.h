/* SPDX-License-Identifier: GPL-3.0-only
 * nbt_carplay to libnbt_a2i_shim.so: the CarPlay call's sound */

/* Copyright (C) 2026 Valentin Radu */
#ifndef NBT_CARPLAY_CALLSHM_H
#define NBT_CARPLAY_CALLSHM_H

#include <stdint.h>
#include "core/contract/ram3_audio.h"

#define CALLSHM_NAME "/nbt-cp-call"   /* /dev/shmem/nbt-cp-call */
#define CALLSHM_MAGIC 0x4e425443u     /* "NBTC" */
#define CALLSHM_RATE 48000u
#define CALLSHM_FRAMES 16384u         /* ~340 ms, a power of two */

struct callshm {
    uint32_t magic, version, rate, frames;
    volatile uint32_t active;   /* a telephony stream is open */
    volatile uint32_t wpos;     /* frames written so far (wraps around) */
    uint32_t reserved[10];
    int16_t ring[CALLSHM_FRAMES];
};

/* the other way: the car's microphone as natp captures it. The shim copies natp's capture buffers here; audio/mic.c takes
 * them while its own capture gets nothing. */
#define MICSHM_NAME "/nbt-cp-mic"      /* /dev/shmem/nbt-cp-mic */
#define MICSHM_MAGIC 0x4e42544du       /* "NBTM" */
#define MICSHM_FRAMES 8192u            /* ~370 ms at 22050 Hz, a power of two */
#define MICSHM_CHANNELS 4u             /* at most this many channels kept per frame */
#define UPSHM_FRAMES 16384u            /* natp's uplink: ~370 ms at 44100 Hz, a power of two */
#define MIC_RAW_FLAG RAM3_CP_MIC_RAW   /* exists: the raw microphone, no downlink into natp's capture */

struct micshm {
    uint32_t magic, version;
    volatile uint32_t rate, channels;   /* natp's capture */
    volatile uint32_t wpos;             /* frames written so far (wraps around) */
    volatile uint32_t stamp_ms;         /* CLOCK_MONOTONIC ms (low 32 bits) of the last write */
    uint32_t reserved[10];
    int16_t ring[MICSHM_FRAMES * MICSHM_CHANNELS];
    volatile uint32_t up_rate, up_wpos, up_stamp_ms, up_reserved;
    int16_t up_ring[UPSHM_FRAMES];
};

#endif
