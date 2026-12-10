/* SPDX-License-Identifier: GPL-3.0-only
 * nbt_carplay: the AirPlay receiver, pair-verify and auth-setup. */

/* Copyright (C) 2026 Valentin Radu */
#include <stdlib.h>
#include <string.h>
#include "plugins/carplay/airplay/session.h"

struct verify_buffers {
    /* sub takes what M3's data decrypts to: up to sizeof(data) - 16 bytes (it had 200: a longer one, which no
     * iPhone sends, was written past it before its tag was checked) */
    unsigned char out[600], sub[300], data[300], nonce[12], sig[64], msg[200];
};

static int verify_m1(struct session* s, const struct request* q, struct response* a, struct verify_buffers* b,
                     unsigned* at)
{
    const unsigned idn = (unsigned)strlen(g_pairing_id);
    unsigned sn = 0;
    if (tlv_get(q->body, q->body_n, T_KEY, s->peer_eph, 32) != 32) {
        tlv_error(a, 2);
        return -1;
    }
    x25519_keys(s->eph_secret, s->eph_public);
    x25519_shared(s->shared, s->eph_secret, s->peer_eph);
    s->have_shared = 0;
    hkdf512(s->shared, 32, "Pair-Verify-Encrypt-Salt", "Pair-Verify-Encrypt-Info", s->verify_key, 32);
    memcpy(b->msg, s->eph_public, 32);
    memcpy(b->msg + 32, g_pairing_id, idn);
    memcpy(b->msg + 32 + idn, s->peer_eph, 32);
    ed25519_sign(b->sig, g_secret, b->msg, 64 + idn);
    tlv_put(b->sub, &sn, T_ID, (const unsigned char*)g_pairing_id, idn);
    tlv_put(b->sub, &sn, T_SIG, b->sig, 64);
    nonce_label(b->nonce, "PV-Msg02");
    aead_seal(s->verify_key, b->nonce, 0, 0, b->sub, sn, b->data);
    tlv_byte(b->out, at, T_STATE, 2);
    tlv_put(b->out, at, T_KEY, s->eph_public, 32);
    tlv_put(b->out, at, T_DATA, b->data, sn + 16);
    say("airplay: pair-verify M1 -> M2");
    cp_step(STEP_AIRPLAY_PAIR, g_opt.wireless ? "CarPlay: AirPlay pairing" : "CarPlay: securing the connection");
    return 0;
}

static void start_encryption(struct session* s)
{
    hkdf512(s->shared, 32, "Control-Salt", "Control-Write-Encryption-Key", s->c.key_read, 32);
    hkdf512(s->shared, 32, "Control-Salt", "Control-Read-Encryption-Key", s->c.key_write, 32);
    s->c.n_read = s->c.n_write = 0;
    s->have_shared = 1;
    s->encrypt_next = 1;   /* after this answer */
    pthread_mutex_lock(&airplay_mutex);
    g_cur = s;             /* the current session from now on (see g_cur) */
    pthread_mutex_unlock(&airplay_mutex);
}

static int verify_m3(struct session* s, const struct request* q, struct response* a, struct verify_buffers* b,
                     unsigned* at)
{
    char id[64];
    int idn;
    const unsigned char* ltpk;
    const int k = tlv_get(q->body, q->body_n, T_DATA, b->data, sizeof(b->data));
    nonce_label(b->nonce, "PV-Msg03");
    if (k < 16 || aead_open(s->verify_key, b->nonce, 0, 0, b->data, (unsigned)k, b->sub)) {
        say("airplay: pair-verify M3 not authentic");
        tlv_error(a, 4);
        return -1;
    }
    idn = tlv_get(b->sub, (unsigned)k - 16, T_ID, (unsigned char*)id, sizeof(id) - 1);
    if (idn <= 0 || tlv_get(b->sub, (unsigned)k - 16, T_SIG, b->sig, 64) != 64) {
        tlv_error(a, 4);
        return -1;
    }
    id[idn] = 0;
    ltpk = pairing_key(id);
    if (!ltpk) {
        say("airplay: pair-verify: iPhone %s is not paired with us (it pairs again)", id);
        tlv_error(a, 4);
        return -1;
    }
    memcpy(b->msg, s->peer_eph, 32);
    memcpy(b->msg + 32, id, (unsigned)idn);
    memcpy(b->msg + 32 + idn, s->eph_public, 32);
    if (ed25519_verify(b->sig, ltpk, b->msg, 64 + (unsigned)idn)) {
        say("airplay: pair-verify: the iPhone's signature is wrong");
        tlv_error(a, 4);
        return -1;
    }
    start_encryption(s);
    tlv_byte(b->out, at, T_STATE, 4);
    say("airplay: pair-verify done: iPhone %s, control connection encrypted from now on", id);
    cp_phase(PH_AIRPLAY_VERIFIED);
    return 0;
}

void pair_verify(struct session* s, const struct request* q, struct response* a)
{
    struct verify_buffers b;
    unsigned char st[1];
    unsigned at = 0;
    int r;
    if (tlv_get(q->body, q->body_n, T_STATE, st, 1) != 1) {
        tlv_error(a, 0);
        return;
    }
    a->type = "application/pairing+tlv8";
    if (st[0] == 1)
        r = verify_m1(s, q, a, &b, &at);
    else if (st[0] == 3)
        r = verify_m3(s, q, a, &b, &at);
    else {
        tlv_error(a, st[0] + 1u);
        return;
    }
    if (r)
        return;
    tlv_answer(a, b.out, at);
}

void auth_setup(const struct request* q, struct response* a)
{
    unsigned char secret[32], pub[32], shared[32], h[20], key[20], iv[20], digest[32], sig[128], enc[128];
    const unsigned char* cert;
    unsigned certn, sl, dn, i, nz = 0;
    if (q->body_n != 33 || q->body[0] != 1 || acp_cert(&cert, &certn)) {
        say("airplay: auth-setup: %u bytes, or no chip", q->body_n);
        a->status = 400;
        return;
    }
    x25519_keys(secret, pub);
    x25519_shared(shared, secret, q->body + 1);
    for (i = 0; i < 32; ++i)
        nz |= shared[i];
    if (!nz) {
        a->status = 400;
        return;
    }
    sha1_of(key, (const unsigned char*)"AES-KEY", 7, shared, 32);
    sha1_of(iv, (const unsigned char*)"AES-IV", 6, shared, 32);
    if (acp_major() >= 3) {   /* 3.0 chips sign SHA-256 */
        sha256_of(digest, pub, 32, q->body + 1, 32);
        dn = 32;
    } else {
        sha1_of(h, pub, 32, q->body + 1, 32);
        memcpy(digest, h, 20);
        dn = 20;
    }
    if (acp_sign(digest, dn, sig, &sl)) {
        a->status = 500;
        return;
    }
    aes128_ctr(key, iv, sig, sl, enc);
    a->body = (unsigned char*)malloc(32 + 4 + certn + 4 + sl);
    if (!a->body) {
        a->status = 500;
        return;
    }
    memcpy(a->body, pub, 32);
    put32(a->body + 32, certn);
    memcpy(a->body + 36, cert, certn);
    put32(a->body + 36 + certn, sl);
    memcpy(a->body + 40 + certn, enc, sl);
    a->body_n = 40 + certn + sl;
    a->type = "application/octet-stream";
    say("airplay: auth-setup: chip certificate and signature sent");
}
