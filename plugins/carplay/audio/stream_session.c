/* SPDX-License-Identifier: GPL-3.0-only
 * nbt_carplay: opens and closes the audio streams of a session */

/* Copyright (C) 2026 Valentin Radu */
#include "plugins/carplay/audio/engine.h"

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
    s->queue = (type == 100 || type == 102) && !strcmp(audio_type, "media") ? Q_MEDIA : Q_PROMPT;
    memcpy(s->key, key, 32);
    s->data = net_udp(0, &s->data_port);
    s->control = net_udp(0, &s->control_port);
    if (s->data < 0 || s->control < 0) {
        net_close(s->data);
        net_close(s->control);
        decoder_close(s->dec);
        s->dec = 0;
        return -1;
    }
    /* the call's stream as it came, while /fs/ram3/nbt-cp-dump-call exists (a WAV in /fs/ram3: to tell the iPhone's
     * sound from ours) */
    if (g_opt.audio_dump || (!strcmp(audio_type, "telephony") && access(RAM3_CP_DUMP_CALL, F_OK) == 0)) {
        char path[300];
        snprintf(path, sizeof(path), "%s/carplay-%d-%s-%lld.wav", g_opt.audio_dump ? g_opt.audio_dump : RAM3_ROOT, type,
                 audio_type, ms_now());
        s->wav = fopen(path, "wb");
        if (s->wav)
            wav_header(s->wav, s->rate, s->channels, 0);
    }
    if (g_opt.wireless && s->queue == Q_MEDIA) {
        pthread_mutex_lock(&g_m);
        if (g_quiet.on == QUIET_PAUSE)
            quiet_end("new media stream");
        g_q[Q_MEDIA].rd = g_q[Q_MEDIA].count = 0;
        g_q[Q_MEDIA].waiting = 1;
        g_q[Q_MEDIA].start_reserve = RATE / 2;
        ++g_quiet.gen;
        pthread_mutex_unlock(&g_m);
    }
    if (pthread_create(&s->thread, 0, stream_thread, s)) {
        net_close(s->data);
        net_close(s->control);
        decoder_close(s->dec);
        s->dec = 0;
        return -1;
    }
    s->on = 1;
    tel_stream(audio_type, 1);
    if (!strcmp(audio_type, "telephony")) {
        s->call = 1;
        if (g_cs) {
            /* the shim starts 40 ms behind the newest sample: silence there, not the end of the last call */
            memset(g_cs->ring, 0, sizeof(g_cs->ring));
            g_cs->active = 1;
        }
        ++g_calls;
    }
    *data_port = s->data_port;
    *control_port = s->control_port;
    say("audio %d (%s): %s %u Hz, %u channel(s) -> %s, ports %u / %u", type, audio_type, codec_name(s->codec),
        s->rate, s->channels, s->queue == Q_MEDIA ? "media" : "prompts", s->data_port, s->control_port);
    return 0;
}

volatile long long audio_key_ms;

static void* call_play_thread(void* arg)
{
    static const unsigned waits[] = {2000, 2000, 3000, 3000, 5000};
    const unsigned gen = (unsigned)(size_t)arg;
    const long long end = ms_now();
    unsigned tries;
    for (tries = 1; tries <= sizeof(waits) / sizeof(waits[0]); ++tries) {
        sleep_ms(waits[tries - 1]);
        if (gen != g_call_gen)
            return 0;   /* another call began */
        if (audio_key_ms > end) {
            say("audio: after the call: a media key of the driver's, no more play from us");
            return 0;
        }
        if (audio_playing) {
            say("audio: after the call: music plays%s", tries == 1 ? " (the iPhone resumed it)" : "");
            return 0;
        }
        input_media_key(tries == 1 ? 1 : 3);
        say("audio: after the call: music did not play again, %s sent (%u)", tries == 1 ? "play" : "play / pause",
            tries);
    }
    say("audio: after the call: music still paused, left so");
    return 0;
}

void audio_call_state(int on)
{
    pthread_t t;
    if (on && !g_call_on) {
        g_call_on = 1;
        ++g_call_gen;
        g_call_played = audio_playing;
        say("audio: a call: %s", g_call_played ? "music was playing (played again after it if the iPhone does not)"
                                                : "no music was playing");
    } else if (!on && g_call_on) {
        g_call_on = 0;
        if (g_call_played && pthread_create(&t, 0, call_play_thread, (void*)(size_t)g_call_gen) == 0)
            pthread_detach(t);
        g_call_played = 0;
    }
}

void audio_stream_close(int type)
{
    int i;
    for (i = 0; i < 3; ++i) {
        struct stream* s = &g_s[i];
        if (!s->on || (type >= 0 && s->type != type))
            continue;
        s->closing = 1;
        pthread_join(s->thread, 0);
        net_close(s->data);
        net_close(s->control);
        if (s->wav) {
            wav_header(s->wav, s->rate, s->channels, s->wav_bytes);
            fclose(s->wav);
        }
        decoder_close(s->dec);
        s->dec = 0;
        say("audio %d (%s): closed after %llu packets", s->type, s->audio_type, s->packets);
        tel_stream(s->audio_type, 0);
        if (!strcmp(s->audio_type, "telephony") && g_calls > 0)
            --g_calls;
        if (!g_calls && g_cs)
            g_cs->active = 0;
        pthread_mutex_lock(&g_m);
        if (g_q[s->queue].count)
            g_q[s->queue].waiting = 0;   /* the rest plays even if shorter than the reserve */
        pthread_mutex_unlock(&g_m);
        s->on = 0;
    }
}

void audio_feedback(struct bp* streams, unsigned long long ntp)
{
    int i;
    for (i = 0; i < 3; ++i) {
        const struct stream* s = &g_s[i];
        struct bp* e;
        if (!s->on)
            continue;
        e = bp_add(streams, bp_dict());
        bp_set(e, "type", bp_int(s->type));
        bp_set(e, "sampleRate", bp_int(s->rate));
        if (s->started) {
            const long long elapsed = ms_now() - s->origin_ms;
            bp_set(e, "streamConnectionID", bp_uint(s->connection));
            bp_set(e, "timestamp", bp_uint(ntp));
            bp_set(e, "timestampRawNs", bp_int(ms_now() * 1000000LL));
            bp_set(e, "sampleTime", bp_uint((s->first_sample + (unsigned long long)elapsed * (unsigned)s->rate / 1000) &
                                            0xffffffffULL));
        }
    }
}
