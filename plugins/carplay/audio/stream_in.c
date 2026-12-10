/* SPDX-License-Identifier: GPL-3.0-only
 * nbt_carplay: receives, reorders and decodes the audio packets of a stream */

/* Copyright (C) 2026 Valentin Radu */
#include "plugins/carplay/audio/reorder.h"

/* one frame at the stream's rate in: frames at the mix rate out (linear interpolation; at the stream's own rate the
 * frame before this one, unchanged). The call ring is always fed at CALLSHM_RATE, the shim's rate. */
static void resample(struct stream* s, struct queue* q, int l, int r)
{
    const int ring = s->call && g_cs;
    while (s->pos < (unsigned)RATE) {
        const int ol = s->prev_l + (int)((long long)(l - s->prev_l) * s->pos / RATE);
        const int orr = s->prev_r + (int)((long long)(r - s->prev_r) * s->pos / RATE);
        q_push(q, ol, orr);
        if (ring && RATE == (int)CALLSHM_RATE)
            callshm_put((ol + orr) / 2);
        s->pos += (unsigned)s->rate;
    }
    s->pos -= RATE;
    if (ring && RATE != (int)CALLSHM_RATE) {   /* the same sums as above, at the ring's rate */
        while (s->call_pos < CALLSHM_RATE) {
            const int ol = s->prev_l + (int)((long long)(l - s->prev_l) * s->call_pos / (int)CALLSHM_RATE);
            const int orr = s->prev_r + (int)((long long)(r - s->prev_r) * s->call_pos / (int)CALLSHM_RATE);
            callshm_put((ol + orr) / 2);
            s->call_pos += (unsigned)s->rate;
        }
        s->call_pos -= CALLSHM_RATE;
    }
    s->prev_l = l;
    s->prev_r = r;
}

void raise_priority_to(int prio)
{
    struct sched_param p;
    int policy;
    pthread_getschedparam(pthread_self(), &policy, &p);
    p.sched_priority = prio;
    pthread_setschedparam(pthread_self(), SCHED_RR, &p);
}

/* wireless: lost packets and timestamp jumps (a jump ends the quiet after next / previous) */
static void track_sequence(struct stream* s, unsigned ts, unsigned seq, int marker)
{
    if (s->have_last) {
        const unsigned step = (seq - s->last_seq) & 0xffffu;
        const int d = (int)(ts - s->last_ts);
        if (step > 1 && step < 100 && s->last_delta && d == s->last_delta * (int)step) {
            if (s->jumps_logged++ < 200)
                say("audio %d: %u packet(s) lost", s->type, step - 1);
        } else if ((s->last_delta && d != s->last_delta * (int)step) || marker) {
            if (s->jumps_logged++ < 200)
                say("audio %d: timestamp %u -> %u (%+d, usual %+d), sequence %u -> %u%s", s->type, s->last_ts, ts,
                    d, s->last_delta, s->last_seq, seq, marker ? ", marker" : "");
            if (s->queue == Q_MEDIA && s->last_delta && d != s->last_delta * (int)step && step < 32768u) {
                pthread_mutex_lock(&g_m);
                if (g_quiet.on == QUIET_SKIP)
                    quiet_end("timestamp jump (the new track)");
                pthread_mutex_unlock(&g_m);
            }
        } else if (!s->last_delta && step == 1 && d > 0)
            s->last_delta = d;
    }
    s->last_ts = ts;
    s->last_seq = seq;
    s->have_last = 1;
}

/* the packet to native-endian samples in place, or decoded into dec; -1: nothing to play */
static int decode_packet(struct stream* s, short* dec, unsigned char* pcm, unsigned* m, unsigned* frames)
{
    unsigned i;
    if (s->dec) {
        const int k = decoder_run(s->dec, pcm, *m, dec, 5760);
        if (k <= 0) {
            if (k < 0 && !s->bad++)
                say("audio %d: %s packet not decoded", s->type, codec_name(s->codec));
            return -1;
        }
        s->rate = decoder_rate(s->dec);
        s->channels = decoder_channels(s->dec);
        *frames = (unsigned)k;
        *m = *frames * 2u * (unsigned)s->channels;
    } else {
        for (i = 0; i + 1 < *m; i += 2) {   /* big-endian samples */
            const unsigned char t = pcm[i];
            pcm[i] = pcm[i + 1];
            pcm[i + 1] = t;
        }
        *frames = *m / (2u * (unsigned)s->channels);
    }
    return 0;
}

/* the CarPlay-only call mode: the ringtone / the voice to their paths (calls/calls.c); the frames left for the mix */
static unsigned to_call_paths(struct stream* s, const short* dec, const unsigned char* pcm, unsigned frames)
{
    const int route = tel_route(s->audio_type);
    const short* in = s->dec ? dec : (const short*)pcm;
    if (route == CP_ROUTE_RING)
        tel_ring_pcm(in, frames, (unsigned)s->channels, (unsigned)s->rate);
    else if (route == CP_ROUTE_CALL)
        tel_call_pcm(in, frames, (unsigned)s->channels, (unsigned)s->rate);
    if (route != CP_ROUTE_MIX)
        frames = 0;   /* on its path, or dropped while the path comes up: never in the media mix */
    return frames;
}

static void queue_frames(struct stream* s, const short* dec, const unsigned char* pcm, unsigned frames)
{
    unsigned i;
    pthread_mutex_lock(&g_m);
    if (s->queue == Q_MEDIA) {
        if (s->quiet_gen != g_quiet.gen) {
            s->quiet_gen = g_quiet.gen;
            s->pos = 0;
            s->call_pos = 0;
            s->prev_l = 0;
            s->prev_r = 0;
        }
        if (media_quiet())
            frames = 0;   /* sent around and after the pause */
    }
    for (i = 0; i < frames; ++i) {
        const short* f = s->dec ? dec + i * s->channels : (const short*)(pcm + i * 2 * s->channels);
        resample(s, &g_q[s->queue], f[0], s->channels > 1 ? f[1] : f[0]);
    }
    if (s->queue == Q_MEDIA)
        q_trim(&g_q[Q_MEDIA]);
    g_q[s->queue].last_in = ms_now();
    pthread_mutex_unlock(&g_m);
}

void process_audio_packet(struct stream* s, short* dec, unsigned char* pcm, unsigned m, unsigned ts, unsigned seq,
                          int marker, unsigned payload_type)
{
    unsigned frames;
    if (g_opt.wireless)
        track_sequence(s, ts, seq, marker);
    if (!s->started) {
        s->started = 1;
        s->first_sample = ts;
        s->origin_ms = ms_now();
        say("audio %d (%s): first packet, %s %u Hz %u channel(s), %u bytes, RTP payload type %u", s->type,
            s->audio_type, codec_name(s->codec), s->rate, s->channels, m, payload_type);
    }
    if (decode_packet(s, dec, pcm, &m, &frames))
        return;
    if (s->wav) {
        fwrite(s->dec ? (const void*)dec : (const void*)pcm, 1, m & ~1u, s->wav);
        s->wav_bytes += m & ~1u;
    }
    if (s->type == 100)
        frames = to_call_paths(s, dec, pcm, frames);
    queue_frames(s, dec, pcm, frames);
}
