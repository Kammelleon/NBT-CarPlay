/* SPDX-License-Identifier: GPL-3.0-only
 * nbt_carplay: the AirPlay receiver, the requests of the control connection. */

/* Copyright (C) 2026 Valentin Radu */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "plugins/carplay/airplay/session.h"
#include "core/contract/ram3_audio.h"
#include "core/contract/ram3_phone.h"
#include "core/contract/ram3_screen.h"

/* modesChanged: who owns the screen and the sound; the speech state (Siri) for nbt_knob (nbt-aa-voice) */
void handle_command(struct session* s, const struct bp* body)
{
    const char* type = bp_text(body, "type");
    const struct bp* params = bp_get(body, "params");
    (void)s;
    if (!type)
        return;
    log_plist("command", body);
    if (!strcmp(type, "modesChanged") && params) {
        const struct bp* states = bp_get(params, "appStates");
        const struct bp* resources = bp_get(params, "resources");
        unsigned i;
        if (states && states->type == BP_ARRAY)
            for (i = 0; i < states->n; ++i)
                if (bp_num_or(states->items[i], "appStateID", -1) == 1) {
                    const long long mode = bp_num_or(states->items[i], "speechMode", -1);
                    if (mode == 1 || mode == 2)
                        flag_set(RAM3_VOICE, 0);
                    else
                        flag_clear(RAM3_VOICE);
                }
        if (resources && resources->type == BP_ARRAY)
            for (i = 0; i < resources->n; ++i)
                if (bp_num_or(resources->items[i], "resourceID", -1) == 2 &&
                    bp_num_or(resources->items[i], "entity", -1) == 1)
                    audio_main_audio_active();
    } else if (!strcmp(type, "disableBluetooth") && params) {
        /* the iPhone's own Bluetooth address: nbt_knob turns the NBT's Bluetooth audio off for it while the file
         * exists (native_service removes it when the session ends), so after a call the music stays with CarPlay */
        const char* id = bp_text(params, "deviceID");
        char text[40];
        if (id && strlen(id) == 17) {
            snprintf(text, sizeof(text), "%s\n", id);
            flag_set(RAM3_BT_OFF, text);
        }
    } else if (!strcmp(type, "requestUI")) {   /* the car's icon pressed (oem_icon): the car's action, nbt_knob */
        const char* url = params ? bp_text(params, "url") : 0;
        flag_set(RAM3_OEM, "carplay\n");
        say("airplay: the iPhone asks for the car's own screen (requestUI%s%s): the car's icon", url ? " " : "",
            url ? url : "");
    } else if (!strcmp(type, "requestViewArea") && params) {
        struct bp* p = bp_dict();
        bp_set(p, "uuid", bp_str(MAIN_UUID));
        bp_set(p, "viewAreaIndex", bp_int(0));
        bp_set(p, "adjacentViewAreas", bp_array());
        bp_set(p, "animationDurationMillis", bp_int(0));
        send_simple("updateViewArea", p);
    }
}

static void handle_setup(struct session* s, const struct request* q, struct response* a)
{
    struct bp* d = bp_decode(q->body, q->body_n);
    const struct bp* streams = bp_get(d, "streams");
    if (!d) {
        a->status = 400;
        return;
    }
    log_plist("SETUP", d);
    if (streams && streams->type == BP_ARRAY)
        setup_streams(s, streams, a);
    else
        setup_session(s, d, a);
    bp_free(d);
}

static void answer_info(struct response* a)
{
    struct bp* info = info_plist();
    say("airplay: /info (%ux%u, view %ux%u, %u fps, %s-hand drive)", g_opt.width, g_opt.height, g_opt.width,
        g_opt.view_height > 0 && g_opt.view_height <= g_opt.height ? g_opt.view_height : g_opt.height, g_opt.fps,
        g_opt.right_hand_drive ? "right" : "left");
    plist_answer(a, info);
}

static void answer_feedback(struct response* a)
{
    struct bp *d = bp_dict(), *streams = bp_set(d, "streams", bp_array());
    audio_feedback(streams, ntp_now());
    if (streams->n)
        plist_answer(a, d);
    else
        bp_free(d);
}

void handle(struct session* s, const struct request* q, struct response* a)
{
    a->status = 200;
    if (!strcmp(q->method, "SETUP")) {
        handle_setup(s, q, a);
        return;
    }
    if (!strcmp(q->method, "RECORD")) {
        say("airplay: RECORD");
        cp_step(STEP_PICTURE, "CarPlay: waiting for the picture");
        return;
    }
    if (!strcmp(q->method, "TEARDOWN")) {
        struct bp* d = bp_decode(q->body, q->body_n);
        teardown(s, d);
        bp_free(d);
        return;
    }
    if (strstr(q->path, "/pair-setup")) {
        pair_setup(s, q, a);
        return;
    }
    if (strstr(q->path, "/pair-verify")) {
        pair_verify(s, q, a);
        return;
    }
    if (strstr(q->path, "/auth-setup")) {
        auth_setup(q, a);
        return;
    }
    if (strstr(q->path, "/info")) {
        answer_info(a);
        return;
    }
    if (!strcmp(q->method, "POST") && strstr(q->path, "/command")) {
        struct bp* d = bp_decode(q->body, q->body_n);
        handle_command(s, d);
        bp_free(d);
        return;
    }
    if (!strcmp(q->method, "POST") && strstr(q->path, "/feedback")) {
        answer_feedback(a);
        return;
    }
    say("airplay: %s %s (%u bytes): answered 200", q->method, q->path, q->body_n);
}

int send_answer(struct session* s, const struct request* q, struct response* a)
{
    unsigned n, wn;
    unsigned char* wire = build_response(q, a, &n);
    int r = -1;
    free(a->body);
    if (!wire)
        return -1;
    if (s->encrypted) {
        unsigned char* sealed = seal_frames(&s->c, wire, n, &wn);
        if (sealed) {
            r = net_send(s->s, sealed, (int)wn);
            free(sealed);
        }
    } else
        r = net_send(s->s, wire, (int)n);
    free(wire);
    if (s->encrypt_next) {
        s->encrypt_next = 0;
        s->encrypted = 1;
    }
    return r;
}
