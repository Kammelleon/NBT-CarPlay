/* SPDX-License-Identifier: GPL-3.0-only
 * nbt_carplay: private to the AirPlay receiver's files, what they share. */

/* Copyright (C) 2026 Valentin Radu */
#ifndef NBT_CARPLAY_AIRPLAY_SESSION_H
#define NBT_CARPLAY_AIRPLAY_SESSION_H

#include <pthread.h>
#include "plugins/carplay/carplay.h"
#include "plugins/carplay/airplay/bplist/bplist.h"
#include "plugins/carplay/airplay/crypto/crypto.h"

#define MAIN_UUID "e5f7a68d-7b0f-4305-984b-974f677a150b"
#define DEVICE_ID (g_opt.device_id[0] ? g_opt.device_id : "02:00:00:00:00:02")
#define BT_ID (g_opt.bt_id[0] ? g_opt.bt_id : "02:00:00:00:00:01")
#define IAP_STREAM_UUID "E9459FD0-BCAD-4C45-820F-1E72447EF2F2"
#define FEATURES 0x615653aee2ULL
#define PLIST "application/x-apple-binary-plist"
#define MIC_PAYLOAD_TYPE 100

enum { T_METHOD = 0, T_ID = 1, T_SALT = 2, T_KEY = 3, T_PROOF = 4, T_DATA = 5, T_STATE = 6, T_ERROR = 7, T_SIG = 10 };

struct cipher {
    unsigned char key_read[32], key_write[32];
    unsigned long long n_read, n_write;
};

struct session {
    int s;
    struct net_addr peer;
    /* pair-setup */
    struct srp srp;
    int srp_ready;
    unsigned char K[64];
    int have_K;
    /* pair-verify */
    unsigned char eph_secret[32], eph_public[32], peer_eph[32], shared[32], verify_key[32];
    int have_shared;
    /* control encryption */
    int encrypted, encrypt_next;
    struct cipher c;
    /* event connection */
    int ev_listen, ev_s;
    struct cipher ev;
    unsigned ev_cseq;
    pthread_t ev_thread;
    int ev_thread_on;
    /* timing */
    int ntp_s;
    unsigned short ntp_peer_port;
    pthread_t ntp_rx, ntp_tx;
    int ntp_on;
    /* streams */
    int screen, audio[3], mic_pending, mic_call;
    struct net_addr mic_to;
    unsigned char mic_key[32];
    int mic_rate, mic_channels, mic_frames, mic_codec;
    int keepalive_s;
    int tunnel;                                         /* the iAP2 stream (130) is ours */
    unsigned char raw[1 << 17], plain[1 << 18];         /* control connection: received, decrypted */
    unsigned char ev_raw[1 << 16], ev_plain[1 << 16];   /* event connection */
    volatile int closing;
};

struct request {
    char method[16], path[128], protocol[16];
    unsigned cseq;
    int has_cseq;
    const unsigned char* body;
    unsigned body_n;
};


struct response {
    int status;
    const char* type;
    unsigned char* body;   /* malloc'ed or 0 */
    unsigned body_n;
};

extern unsigned char g_secret[64];
extern unsigned char g_public[32];
extern char g_pairing_id[40];
extern pthread_mutex_t airplay_mutex;
extern struct session* g_cur;
extern int g_sessions;
extern int g_open;
extern const struct iap2_carplay* g_wireless;

const unsigned char* pairing_key(const char* id);
void pairing_save(const char* id, const unsigned char key[32]);
int tlv_get(const unsigned char* b, unsigned n, unsigned type, unsigned char* out, unsigned size);
void tlv_put(unsigned char* b, unsigned* at, unsigned type, const unsigned char* v, unsigned n);
void tlv_byte(unsigned char* b, unsigned* at, unsigned type, unsigned v);
void tlv_error(struct response* a, unsigned state);
void tlv_answer(struct response* a, const unsigned char* out, unsigned at);
unsigned char* seal_frames(struct cipher* c, const unsigned char* in, unsigned n, unsigned* out_n);
int open_frames(struct cipher* c, unsigned char* buf, unsigned* bufn, unsigned char* plain, unsigned* plainn,
                       unsigned plain_size);
int parse_request(const unsigned char* buf, unsigned n, struct request* r);
unsigned char* build_response(const struct request* q, const struct response* a, unsigned* n);
void plist_answer(struct response* a, struct bp* v);
void log_plist(const char* what, const struct bp* v);
struct bp* info_plist(void);
void info_display(struct bp* d);
void info_hid_devices(struct bp* d);
unsigned char* png_rgba(unsigned size, const unsigned char* rgba, unsigned* out_n);
void oem_icon(struct bp* d);
void pair_setup(struct session* s, const struct request* q, struct response* a);
void pair_verify(struct session* s, const struct request* q, struct response* a);
void auth_setup(const struct request* q, struct response* a);
int event_send(struct bp* command);
void* event_thread(void* arg);
void send_simple(const char* type, struct bp* params);
void tunnel_close(void);
int tunnel_open(const struct session* s, unsigned long long seed, unsigned short* port);
unsigned long long ntp_now(void);
void* timing_rx(void* arg);
void* timing_tx(void* arg);
void setup_session(struct session* s, const struct bp* d, struct response* a);
void setup_streams(struct session* s, const struct bp* list, struct response* a);
void teardown(struct session* s, const struct bp* d);
void handle_command(struct session* s, const struct bp* body);
void handle(struct session* s, const struct request* q, struct response* a);
int send_answer(struct session* s, const struct request* q, struct response* a);

#endif
