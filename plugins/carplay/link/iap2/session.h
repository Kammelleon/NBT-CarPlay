/* SPDX-License-Identifier: GPL-3.0-only
 * nbt_carplay: iAP2 link state and the functions the parts of the iAP2 code share. */

/* Copyright (C) 2026 Valentin Radu */
#ifndef NBT_CARPLAY_IAP2_SESSION_H
#define NBT_CARPLAY_IAP2_SESSION_H

#include "plugins/carplay/carplay.h"

enum { CONTROL = 10, QUEUE = 64 };

/* wireless 2, as 1 is the wireless CarPlay transport there */
#define ROUTE_GUIDANCE_ID(cp) ((cp)->wireless ? 2u : 1u)

struct link {
    const struct iap2_io* io;
    const struct iap2_carplay* cp;
    int mode;
    const char* name;
    unsigned char in[140000];
    unsigned inn;
    unsigned sent_seq, last_rx, synced, peer_maxlen, peer_acks, peer_window, normal;
    unsigned wire_seq, acked, marker_seen, syn_sent;
    long long syn_at, marker_at;
    unsigned char csm[140000];
    unsigned csmn;
    unsigned char frame[70000], msg[70000];
    unsigned char* queue[QUEUE];   /* Bluetooth: whole packets waiting for the iPhone's window */
    unsigned queue_n[QUEUE], queued;
    int identified, authenticated, failed, started, carplay_sent, wifi_sent, wifi_after;
    int basic;   /* the identification without the cluster's messages (PHONE_MSGS), after the iPhone rejected them */
    long long lists_at;   /* StartListUpdates once more then (0: done) */
    int lists_seen;       /* a ListUpdate came */
    unsigned skipped;     /* data packets that were not the next one in sequence: dropped (diagnostic) */
};

struct np_state {
    char title[128], artist[128];
    unsigned index, count;
    char written[300];
};

enum { LIST_MAX = 30 };

struct list_entry {
    char number[64], name[96];
    int type;
};

struct phone_list {
    struct list_entry e[LIST_MAX];
    unsigned n;
    int logged;
};

#define NAV_STATE RAM3_NAV_STATE

struct route_state {
    unsigned seq, state, unit, cur, next, has_next, lane, lanes_on;
    long long dist, written;
    char dist_text[16];
};

/* 1 = on the route, 6 = "proceed to the route" */
#define GUIDING (g_rg.state == 1 || g_rg.state == 6)

void end_reason(const struct link* l, int result);
unsigned char csum(const unsigned char* b, unsigned n);
int wire(struct link* l, const unsigned char* f, unsigned n);
int flush(struct link* l);
int link_packet(struct link* l, unsigned control, unsigned seq, unsigned session, const unsigned char* p,
                       unsigned n);
int csm_send(struct link* l, unsigned id, const unsigned char* params, unsigned n);
unsigned prm(unsigned char* b, unsigned at, unsigned id, const void* data, unsigned n);
unsigned prm_str(unsigned char* b, unsigned at, unsigned id, const char* s);
unsigned prm_u8(unsigned char* b, unsigned at, unsigned id, unsigned v);
unsigned prm_u16(unsigned char* b, unsigned at, unsigned id, unsigned v);
unsigned prm_u32(unsigned char* b, unsigned at, unsigned id, unsigned v);
unsigned prm_u16s(unsigned char* b, unsigned at, unsigned id, const unsigned short* v, unsigned count);
const unsigned char* prm_find(const unsigned char* p, unsigned n, unsigned id, unsigned* len);
int send_identification(struct link* l);
void start_lists(struct link* l);
void start_control(struct link* l);
void wifi_configuration(struct link* l);
void carplay_start(struct link* l);
void text_of(char* out, unsigned size, const unsigned char* v, unsigned n);
void cluster_write(const char* path, const char* text);
extern struct np_state g_np;
void now_playing(struct link* l, const unsigned char* p, unsigned n);
void call_state(struct link* l, const unsigned char* p, unsigned n);
void communications(struct link* l, const unsigned char* p, unsigned n);
extern struct phone_list g_rec, g_fav;
void lists(struct link* l, const unsigned char* p, unsigned n);
void commands(struct link* l);
int np_text(const unsigned char* g, unsigned len, unsigned id, char* out, unsigned size);
extern struct route_state g_rg;
void nav_write(void);
void manoeuvre(const unsigned char* p, unsigned n);
void lane_guidance(const unsigned char* p, unsigned n);
void route_guidance(const unsigned char* p, unsigned n);
void on_message(struct link* l, unsigned id, const unsigned char* p, unsigned n);

#endif
