/* SPDX-License-Identifier: GPL-3.0-only
 * nbt_carplay: opens an audio stream of a session (format, ports, dump file, thread) */

/* Copyright (C) 2026 Valentin Radu */
#include "plugins/carplay/audio/engine.h"

/* the stream's codec, rate and channels from its format, and its decoder; -1: not taken */
static int stream_format(struct stream* s, int type, const char* audio_type, unsigned long long format)
{
    if (audio_format(format, &s->codec, &s->rate, &s->channels)) {
        say("audio %d (%s): format 0x%llx not taken", type, audio_type, format);
        return -1;
    }
    if (s->codec != CODEC_LPCM && !(s->dec = decoder_open(s->codec, s->rate, s->channels))) {
        say("audio %d (%s): no %s decoder for %d Hz %d channel(s)", type, audio_type, codec_name(s->codec), s->rate,
            s->channels);
        return -1;
    }
    if (s->dec) {
        s->rate = decoder_rate(s->dec);
        s->channels = decoder_channels(s->dec);
    }
    return 0;
}

static void stream_close_ports_and_decoder(struct stream* s)
{
    net_close(s->data);
    net_close(s->control);
    decoder_close(s->dec);
    s->dec = 0;
}

/* the call's stream as it came, while /fs/ram3/nbt-cp-dump-call exists (a WAV in /fs/ram3: to tell the iPhone's
 * sound from ours) */
static void stream_open_wav(struct stream* s, int type, const char* audio_type)
{
    char path[300];
    snprintf(path, sizeof(path), "%s/carplay-%d-%s-%lld.wav", g_opt.audio_dump ? g_opt.audio_dump : RAM3_ROOT, type,
             audio_type, ms_now());
    s->wav = fopen(path, "wb");
    if (s->wav)
        wav_header(s->wav, s->rate, s->channels, 0);
}

static void media_queue_restart(void)
{
    pthread_mutex_lock(&g_m);
    if (g_quiet.on == QUIET_PAUSE)
        quiet_end("new media stream");
    g_q[Q_MEDIA].rd = g_q[Q_MEDIA].count = 0;
    g_q[Q_MEDIA].waiting = 1;
    g_q[Q_MEDIA].start_reserve = RATE / 2;
    ++g_quiet.gen;
    pthread_mutex_unlock(&g_m);
}

static void stream_mark_call(struct stream* s)
{
    s->call = 1;
    if (g_cs) {
        /* the shim starts 40 ms behind the newest sample: silence there, not the end of the last call */
        memset(g_cs->ring, 0, sizeof(g_cs->ring));
        g_cs->active = 1;
    }
    ++g_calls;
}

int audio_stream_open(int type, const char* audio_type, unsigned long long format, unsigned long long connection,
                      const unsigned char key[32], unsigned short* data_port, unsigned short* control_port)
{
    struct stream* s;
    if (type < 100 || type > 102)
        return -1;
    audio_stream_close(type);
    s = &g_s[type - 100];
    memset(s, 0, sizeof(*s));
    s->type = type;
    snprintf(s->audio_type, sizeof(s->audio_type), "%s", audio_type);
    s->format = format;
    s->connection = connection;
    if (stream_format(s, type, audio_type, format))
        return -1;
    s->queue = (type == 100 || type == 102) && !strcmp(audio_type, "media") ? Q_MEDIA : Q_PROMPT;
    memcpy(s->key, key, 32);
    s->data = net_udp(0, &s->data_port);
    s->control = net_udp(0, &s->control_port);
    if (s->data < 0 || s->control < 0) {
        stream_close_ports_and_decoder(s);
        return -1;
    }
    if (g_opt.audio_dump || (!strcmp(audio_type, "telephony") && access(RAM3_CP_DUMP_CALL, F_OK) == 0))
        stream_open_wav(s, type, audio_type);
    if (g_opt.wireless && s->queue == Q_MEDIA)
        media_queue_restart();
    if (pthread_create(&s->thread, 0, stream_thread, s)) {
        stream_close_ports_and_decoder(s);
        return -1;
    }
    s->on = 1;
    tel_stream(audio_type, 1);
    if (!strcmp(audio_type, "telephony"))
        stream_mark_call(s);
    *data_port = s->data_port;
    *control_port = s->control_port;
    say("audio %d (%s): %s %u Hz, %u channel(s) -> %s, ports %u / %u", type, audio_type, codec_name(s->codec),
        s->rate, s->channels, s->queue == Q_MEDIA ? "media" : "prompts", s->data_port, s->control_port);
    return 0;
}
