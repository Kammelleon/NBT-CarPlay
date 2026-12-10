/* SPDX-License-Identifier: GPL-3.0-only
 * nbt_carplay: the car's microphone to the iPhone (Siri, calls), start and stop */

/* Copyright (C) 2026 Valentin Radu */
#include "plugins/carplay/audio/capture.h"

static pthread_t g_thread;

static int g_on;

volatile int mic_closing;

struct net_addr mic_to;

unsigned char mic_key[32];

int mic_rate, mic_channels, mic_frames, mic_codec;

int mic_payload_type;  /* of our RTP packets: what mic_start was given */

int mic_call;   /* the main audio stream is a call's (audioType telephony), not Siri's */

volatile int mic_capturing;   /* our own A2I capture is open (calls/calls.c: the microphone is down when it is not) */

int mic_capture_open(void)
{
    return mic_capturing;
}

void mic_start(const struct net_addr* to, const unsigned char key[32], int codec, int rate, int channels,
               int payload_type, int frames_per_packet, int call)
{
    mic_stop();
    if ((codec != CODEC_LPCM && codec != CODEC_OPUS) || rate < 8000 || channels < 1 || channels > 2) {
        say("mic: the iPhone's format (%s %d Hz %d ch) is not taken", codec_name(codec), rate, channels);
        return;
    }
    mic_codec = codec;
    mic_to = *to;
    memcpy(mic_key, key, 32);
    mic_rate = rate;
    mic_channels = channels;
    mic_frames = frames_per_packet > 0 && frames_per_packet <= 4096 ? frames_per_packet : 0;
    mic_payload_type = payload_type;
    mic_call = call;
    mic_closing = 0;
    g_on = !pthread_create(&g_thread, 0, mic_thread, 0);
}

void mic_stop(void)
{
    if (!g_on)
        return;
    mic_closing = 1;
    pthread_join(g_thread, 0);
    g_on = 0;
}
