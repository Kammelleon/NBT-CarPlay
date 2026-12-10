/* SPDX-License-Identifier: GPL-3.0-only
 * nbt_carplay: the AirPlay receiver, SETUP and TEARDOWN of the session and its streams. */

/* Copyright (C) 2026 Valentin Radu */
#include <stdio.h>
#include <string.h>
#include "plugins/carplay/airplay/session.h"

static int is_current(const struct session* s)
{
    int r;
    pthread_mutex_lock(&airplay_mutex);
    r = g_cur == s;
    pthread_mutex_unlock(&airplay_mutex);
    return r;
}

static void stream_key(const struct session* s, unsigned long long connection, const char* label, unsigned char key[32])
{
    char salt[64];
    snprintf(salt, sizeof(salt), "DataStream-Salt%llu", connection);
    hkdf512(s->shared, 32, salt, label, key, 32);
}

void setup_session(struct session* s, const struct bp* d, struct response* a)
{
    struct bp *answer = bp_dict(), *features;
    const struct bp* asked = bp_get(d, "features");
    unsigned short ev_port = 0, ntp_port = 0;
    unsigned i;
    const char* name = bp_text(d, "name");
    const char* model = bp_text(d, "model");
    if (name || model)
        say("airplay: iPhone \"%s\" (%s, %s)", name ? name : "?", model ? model : "?",
            bp_text(d, "deviceID") ? bp_text(d, "deviceID") : "?");
    s->ntp_peer_port = (unsigned short)bp_num_or(d, "timingPort", 0);
    if (s->ev_listen < 0) {
        s->ev_listen = net_tcp_listen(0, &ev_port);
        if (s->ev_listen >= 0 && !pthread_create(&s->ev_thread, 0, event_thread, s))
            s->ev_thread_on = 1;
    }
    if (s->ntp_s < 0) {
        s->ntp_s = net_udp(0, &ntp_port);
        if (s->ntp_s >= 0 && !pthread_create(&s->ntp_rx, 0, timing_rx, s)) {
            s->ntp_on = 1;   /* answers the iPhone's requests */
            if (s->ntp_peer_port && !pthread_create(&s->ntp_tx, 0, timing_tx, s))
                s->ntp_on = 2;   /* and asks it every second */
        }
    }
    bp_set(answer, "timingPort", bp_int(ntp_port));
    bp_set(answer, "eventPort", bp_int(ev_port));
    if (bp_num_or(d, "keepAliveLowPower", 0) && s->keepalive_s < 0) {
        unsigned short kp = 0;
        s->keepalive_s = net_udp(0, &kp);   /* never read: what comes is dropped once its queue is full */
        bp_set(answer, "keepAlivePort", bp_int(kp));
    }
    features = bp_set(answer, "enabledFeatures", bp_array());
    if (asked && asked->type == BP_ARRAY)
        for (i = 0; i < asked->n; ++i)
            if (asked->items[i]->type == BP_STR && !strcmp(asked->items[i]->s, "viewAreas"))
                bp_add(features, bp_str("viewAreas"));
    log_plist("SETUP answer", answer);
    plist_answer(a, answer);
}

static void screen_stream(struct session* s, struct bp* streams, const unsigned char key[32])
{
    unsigned short port = 0;
    struct bp* e;
    if (screen_open(key, &port))
        return;
    s->screen = 1;
    e = bp_add(streams, bp_dict());
    bp_set(e, "type", bp_int(110));
    bp_set(e, "dataPort", bp_int(port));
    say("airplay: screen stream on port %u", port);
    if (g_opt.wireless)   /* wired: RECORD and its stage came first (carplay.h) */
        cp_step(STEP_SCREEN, "CarPlay: setting up the screen");
}

/* the microphone: the iPhone gives its port in the main audio stream's SETUP */
static void mic_target(struct session* s, const struct bp* st, unsigned long long connection,
                       unsigned long long fmt, const char* audio_type)
{
    int ch = 1, codec = 0, rate = 0;
    s->mic_to = s->peer;
    s->mic_to.port = (unsigned short)bp_num_or(st, "dataPort", 0);
    stream_key(s, connection, "DataStream-Input-Encryption-Key", s->mic_key);
    audio_format(fmt, &codec, &rate, &ch);
    s->mic_codec = codec;
    s->mic_rate = rate;
    s->mic_channels = ch;
    s->mic_frames = (int)bp_num_or(st, "framesPerPacket", 0);
    s->mic_call = audio_type && !strcmp(audio_type, "telephony");
    s->mic_pending = 1;
}

static void audio_stream(struct session* s, const struct bp* st, struct bp* streams, long long type,
                         unsigned long long connection, const unsigned char key[32])
{
    unsigned short dp = 0, cport = 0;
    const char* audio_type = bp_text(st, "audioType");
    const unsigned long long fmt = (unsigned long long)bp_num_or(st, "audioFormat", 0);
    struct bp* e;
    if (!g_opt.audio ||
        audio_stream_open((int)type, audio_type ? audio_type : "default", fmt, connection, key, &dp, &cport))
        return;
    s->audio[type - 100] = 1;
    e = bp_add(streams, bp_dict());
    bp_set(e, "type", bp_int(type));
    bp_set(e, "dataPort", bp_int(dp));
    bp_set(e, "controlPort", bp_int(cport));
    bp_set(e, "streamConnectionID", bp_uint(connection));
    if (type == 100 && g_opt.mic && bp_num_or(st, "dataPort", 0) > 0)
        mic_target(s, st, connection, fmt, audio_type);
}

static void tunnel_stream(struct session* s, const struct bp* st, struct bp* streams, const struct bp* idv,
                          unsigned long long connection)
{
    const struct bp* sv = bp_get(st, "seed");
    unsigned short port = 0;
    struct bp* e;
    if (tunnel_open(s, sv && sv->type == BP_INT ? sv->u : 0, &port))
        return;
    s->tunnel = 1;
    e = bp_add(streams, bp_dict());
    bp_set(e, "type", bp_int(130));
    bp_set(e, "streamID", bp_int(1));
    bp_set(e, "dataPort", bp_int(port));
    if (idv)
        bp_set(e, "streamConnectionID", bp_uint(connection));
    say("airplay: iAP2 tunnel on port %u", port);
}

void setup_streams(struct session* s, const struct bp* list, struct response* a)
{
    struct bp *answer, *streams;
    unsigned i;
    if (!is_current(s)) {   /* an older session would close the current one's screen and sound */
        say("airplay: SETUP of streams from a session that is not the current one: refused");
        a->status = 403;
        return;
    }
    answer = bp_dict();
    streams = bp_set(answer, "streams", bp_array());
    for (i = 0; i < list->n; ++i) {
        const struct bp* st = list->items[i];
        const long long type = bp_num_or(st, "type", -1);
        const struct bp* idv = bp_get(st, "streamConnectionID");
        const unsigned long long connection = idv && idv->type == BP_INT ? idv->u : 0;
        unsigned char key[32];
        if (!s->have_shared) {
            say("airplay: SETUP of a stream before pair-verify");
            break;
        }
        stream_key(s, connection, "DataStream-Output-Encryption-Key", key);
        if (type == 110)
            screen_stream(s, streams, key);
        else if (type >= 100 && type <= 102)
            audio_stream(s, st, streams, type, connection, key);
        else if (type == 130 && g_wireless && bp_text(st, "clientTypeUUID") &&
                 !strcasecmp(bp_text(st, "clientTypeUUID"), IAP_STREAM_UUID))
            tunnel_stream(s, st, streams, idv, connection);
        else
            say("airplay: stream type %lld not offered", type);
    }
    log_plist("SETUP streams answer", answer);
    plist_answer(a, answer);
    if (s->screen) {
        cp_phase(PH_AIRPLAY_SETUP);
        cp_reached(STOP_AIRPLAY);
    }
}

void teardown(struct session* s, const struct bp* d)
{
    const struct bp* list = bp_get(d, "streams");
    unsigned i;
    if (!is_current(s)) {
        say("airplay: TEARDOWN from a session that is not the current one: ignored");
        return;
    }
    if (!list || list->type != BP_ARRAY || !list->n) {
        say("airplay: TEARDOWN of everything");
        screen_close();
        audio_stream_close(-1);
        mic_stop();
        if (s->tunnel)
            tunnel_close();
        s->screen = s->tunnel = 0;
        memset(s->audio, 0, sizeof(s->audio));
        return;
    }
    for (i = 0; i < list->n; ++i) {
        const long long type = bp_num_or(list->items[i], "type", -1);
        say("airplay: TEARDOWN of stream %lld", type);
        if (type == 110) {
            screen_close();
            s->screen = 0;
        } else if (type == 130 && s->tunnel) {
            tunnel_close();
            s->tunnel = 0;
        } else if (type >= 100 && type <= 102) {
            if (type == 100)
                mic_stop();
            audio_stream_close((int)type);
            s->audio[type - 100] = 0;
        }
    }
}
