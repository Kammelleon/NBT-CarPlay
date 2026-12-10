/* SPDX-License-Identifier: GPL-3.0-only
 * nbt_carplay: the AirPlay receiver, the event connection and the commands to the iPhone. */

/* Copyright (C) 2026 Valentin Radu */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "plugins/carplay/airplay/session.h"

/* a command to the current session's iPhone over the event connection (any thread); takes command */
int event_send(struct bp* command)
{
    char head[200];
    unsigned char *body, *plain, *wire;
    unsigned bn, wn;
    int k, r = -1;
    struct session* s;
    body = bp_encode(command, &bn);
    bp_free(command);
    if (!body)
        return -1;
    pthread_mutex_lock(&airplay_mutex);   /* the session is not freed while this is held (session_end) */
    s = g_cur;
    if (!s || s->ev_s < 0) {
        pthread_mutex_unlock(&airplay_mutex);
        free(body);
        return -1;
    }
    k = snprintf(head, sizeof(head), "POST /command RTSP/1.0\r\nContent-Type: " PLIST
                                     "\r\nContent-Length: %u\r\nCSeq: %u\r\n\r\n",
                 bn, ++s->ev_cseq);
    plain = (unsigned char*)malloc((unsigned)k + bn);
    if (plain) {
        memcpy(plain, head, (unsigned)k);
        memcpy(plain + k, body, bn);
        wire = seal_frames(&s->ev, plain, (unsigned)k + bn, &wn);
        if (wire) {
            r = net_send(s->ev_s, wire, (int)wn);
            free(wire);
        }
        free(plain);
    }
    pthread_mutex_unlock(&airplay_mutex);
    free(body);
    return r;
}

static int accept_events(struct session* s)
{
    struct net_addr peer;
    int c = -1;
    while (!s->closing && !g_stop) {
        c = net_accept(s->ev_listen, &peer, 1000);
        if (c >= 0)
            break;
        if (c == -1)
            return -1;
    }
    return c;
}

static void set_event_socket(struct session* s, int c)
{
    pthread_mutex_lock(&airplay_mutex);
    s->ev_s = c;
    pthread_mutex_unlock(&airplay_mutex);
}

/* a request from the iPhone: a command is carried out, every request answered with 200 */
static void answer_request(struct session* s, int c, const struct request* q)
{
    struct response a;
    unsigned char* wire;
    unsigned wn;
    memset(&a, 0, sizeof(a));
    a.status = 200;
    if (!strcmp(q->method, "POST") && strstr(q->path, "/command")) {
        struct bp* body = bp_decode(q->body, q->body_n);
        handle_command(s, body);
        bp_free(body);
    }
    wire = build_response(q, &a, &wn);
    if (wire) {
        unsigned sealed_n;
        unsigned char* sealed;
        pthread_mutex_lock(&airplay_mutex);
        sealed = seal_frames(&s->ev, wire, wn, &sealed_n);
        if (sealed) {
            net_send(c, sealed, (int)sealed_n);
            free(sealed);
        }
        pthread_mutex_unlock(&airplay_mutex);
        free(wire);
    }
}

/* the whole messages in plain, handled and removed; negative: an unreadable one */
static int handle_messages(struct session* s, int c, unsigned char* plain, unsigned* pn)
{
    struct request q;
    int used;
    while ((used = parse_request(plain, *pn, &q)) > 0) {
        if (strncmp(q.method, "RTSP/", 5) && strncmp(q.method, "HTTP/", 5))   /* a request, not an answer */
            answer_request(s, c, &q);
        memmove(plain, plain + used, *pn - (unsigned)used);
        *pn -= (unsigned)used;
    }
    return used;
}

void* event_thread(void* arg)
{
    struct session* s = (struct session*)arg;
    unsigned char* buf = s->ev_raw;
    unsigned char* plain = s->ev_plain;
    unsigned bn = 0, pn = 0;
    const int c = accept_events(s);
    if (c < 0)
        return 0;
    hkdf512(s->shared, 32, "Events-Salt", "Events-Write-Encryption-Key", s->ev.key_write, 32);
    hkdf512(s->shared, 32, "Events-Salt", "Events-Read-Encryption-Key", s->ev.key_read, 32);
    s->ev.n_read = s->ev.n_write = 0;
    set_event_socket(s, c);
    say("airplay: event connection up");
    while (!s->closing && !g_stop) {
        const int r = net_recv(c, buf + bn, (int)(sizeof(s->ev_raw) - bn), 1000);
        if (r == -2)
            continue;
        if (r <= 0)
            break;
        bn += (unsigned)r;
        if (open_frames(&s->ev, buf, &bn, plain, &pn, sizeof(s->ev_plain))) {
            say("airplay: event connection: frame not authentic");
            break;
        }
        if (handle_messages(s, c, plain, &pn) < 0) {
            say("airplay: event connection: unreadable message");
            break;
        }
    }
    say("airplay: event connection closed");
    set_event_socket(s, -1);
    net_close(c);
    return 0;
}

void airplay_hid(unsigned uid, const unsigned char* report, unsigned n)
{
    struct bp* c = bp_dict();
    char id[16];
    snprintf(id, sizeof(id), "%x", uid);
    bp_set(c, "type", bp_str("hidSendReport"));
    bp_set(c, "uuid", bp_str(id));
    bp_set(c, "hidReport", bp_data(report, n));
    event_send(c);
}

void send_simple(const char* type, struct bp* params)
{
    struct bp* c = bp_dict();
    bp_set(c, "type", bp_str(type));
    bp_set(c, "params", params ? params : bp_dict());
    event_send(c);
}

void airplay_siri(void)
{
    struct bp* p = bp_dict();
    bp_set(p, "siriAction", bp_int(2));
    send_simple("requestSiri", p);
    p = bp_dict();
    bp_set(p, "siriAction", bp_int(3));
    send_simple("requestSiri", p);
}

void airplay_key_frame(void)
{
    send_simple("forceKeyFrame", 0);
}

void airplay_request_ui(const char* url)
{
    struct bp* p = bp_dict();
    char how[16] = {0};
    const int show = file_read("/var/opt/hmi/data/rw/NbtAndroidAutoRT/carplay.ui-command", how, sizeof(how) - 1) > 0 &&
                     !strncmp(how, "showUI", 6);
    if (show)
        bp_set(p, "uuid", bp_str(MAIN_UUID));
    if (url && *url)
        bp_set(p, "url", bp_str(url));
    send_simple(show ? "showUI" : "requestUI", p);
    say("airplay: %s %s", show ? "showUI" : "requestUI", url && *url ? url : "(CarPlay's home)");
}
