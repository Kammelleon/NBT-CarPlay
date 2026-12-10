/* SPDX-License-Identifier: GPL-3.0-only
 * nbt_carplay: the AirPlay receiver, pair-setup. */

/* Copyright (C) 2026 Valentin Radu */
#include <string.h>
#include "plugins/carplay/airplay/session.h"

struct setup_buffers {
    unsigned char A[400], proof[64], data[1024], plain[1024], sub[512], out[1100];
};

static int setup_m1(struct session* s, struct response* a, unsigned char* out, unsigned* at)
{
    const long long t0 = ms_now();
    const unsigned char* bp = s->srp.B;
    unsigned bn = (unsigned)sizeof(s->srp.B);
    if (srp_start(&s->srp, "Pair-Setup", "3939")) {
        tlv_error(a, 2);
        return -1;
    }
    s->srp_ready = 1;
    say("airplay: pair-setup M1 -> M2 (SRP in %lld ms)", ms_now() - t0);
    cp_step(STEP_AIRPLAY_PAIR, g_opt.wireless ? "CarPlay: AirPlay pairing" : "CarPlay: securing the connection");
    tlv_byte(out, at, T_STATE, 2);
    while (bn > 1 && !*bp) {
        ++bp;
        --bn;
    }
    tlv_put(out, at, T_KEY, bp, bn);
    tlv_put(out, at, T_SALT, s->srp.salt, sizeof(s->srp.salt));
    return 0;
}

static int setup_m3(struct session* s, const struct request* q, struct response* a, struct setup_buffers* b,
                    unsigned* at)
{
    unsigned char M2[64];
    const int an = tlv_get(q->body, q->body_n, T_KEY, b->A, sizeof(b->A));
    const int pn = tlv_get(q->body, q->body_n, T_PROOF, b->proof, sizeof(b->proof));
    if (!s->srp_ready || an <= 0 || pn != 64 ||
        srp_verify(&s->srp, b->A, (unsigned)an, b->proof, (unsigned)pn, s->K, M2)) {
        say("airplay: pair-setup M3: wrong proof (A %d bytes)", an);
        tlv_error(a, 4);
        return -1;
    }
    s->have_K = 1;
    say("airplay: pair-setup M3 -> M4");
    tlv_byte(b->out, at, T_STATE, 4);
    tlv_put(b->out, at, T_PROOF, M2, 64);
    return 0;
}

/* m bytes of M5's decrypted data: the iPhone's id, long-term key and signature, checked and saved */
static int setup_m5_identity(struct session* s, struct response* a, const unsigned char* plain, unsigned m,
                             unsigned char sign_key[32])
{
    unsigned char ltpk[32], sig[64], msg[200];
    char id[64];
    const int idn = tlv_get(plain, m, T_ID, (unsigned char*)id, sizeof(id) - 1);
    if (idn <= 0 || tlv_get(plain, m, T_KEY, ltpk, 32) != 32 || tlv_get(plain, m, T_SIG, sig, 64) != 64) {
        tlv_error(a, 6);
        return -1;
    }
    id[idn] = 0;
    hkdf512(s->K, 64, "Pair-Setup-Controller-Sign-Salt", "Pair-Setup-Controller-Sign-Info", sign_key, 32);
    memcpy(msg, sign_key, 32);
    memcpy(msg + 32, id, (unsigned)idn);
    memcpy(msg + 32 + idn, ltpk, 32);
    if (ed25519_verify(sig, ltpk, msg, 64 + (unsigned)idn)) {
        say("airplay: pair-setup M5: the iPhone's signature is wrong");
        tlv_error(a, 6);
        return -1;
    }
    pairing_save(id, ltpk);
    say("airplay: pair-setup M5: iPhone %s paired", id);
    return 0;
}

/* sign_key: the one M5 used, overwritten here */
static void setup_m6(struct session* s, struct setup_buffers* b, const unsigned char* key, unsigned char* nonce,
                     unsigned char sign_key[32], unsigned* at)
{
    unsigned char sig[64], msg[200];
    unsigned sn = 0;
    hkdf512(s->K, 64, "Pair-Setup-Accessory-Sign-Salt", "Pair-Setup-Accessory-Sign-Info", sign_key, 32);
    memcpy(msg, sign_key, 32);
    memcpy(msg + 32, g_pairing_id, strlen(g_pairing_id));
    memcpy(msg + 32 + strlen(g_pairing_id), g_public, 32);
    ed25519_sign(sig, g_secret, msg, 64 + (unsigned)strlen(g_pairing_id));
    tlv_put(b->sub, &sn, T_ID, (const unsigned char*)g_pairing_id, (unsigned)strlen(g_pairing_id));
    tlv_put(b->sub, &sn, T_KEY, g_public, 32);
    tlv_put(b->sub, &sn, T_SIG, sig, 64);
    nonce_label(nonce, "PS-Msg06");
    aead_seal(key, nonce, 0, 0, b->sub, sn, b->data);
    tlv_byte(b->out, at, T_STATE, 6);
    tlv_put(b->out, at, T_DATA, b->data, sn + 16);
}

static int setup_m5(struct session* s, const struct request* q, struct response* a, struct setup_buffers* b,
                    unsigned* at)
{
    unsigned char key[32], nonce[12], sign_key[32];
    const int k = tlv_get(q->body, q->body_n, T_DATA, b->data, sizeof(b->data));
    if (!s->have_K || k < 16) {
        tlv_error(a, 6);
        return -1;
    }
    hkdf512(s->K, 64, "Pair-Setup-Encrypt-Salt", "Pair-Setup-Encrypt-Info", key, 32);
    nonce_label(nonce, "PS-Msg05");
    if (aead_open(key, nonce, 0, 0, b->data, (unsigned)k, b->plain)) {
        say("airplay: pair-setup M5 not authentic");
        tlv_error(a, 6);
        return -1;
    }
    if (setup_m5_identity(s, a, b->plain, (unsigned)k - 16, sign_key))
        return -1;
    setup_m6(s, b, key, nonce, sign_key, at);
    return 0;
}

void pair_setup(struct session* s, const struct request* q, struct response* a)
{
    struct setup_buffers b;
    unsigned char st[1];
    unsigned at = 0;
    int r;
    if (tlv_get(q->body, q->body_n, T_STATE, st, 1) != 1) {
        tlv_error(a, 0);
        return;
    }
    a->type = "application/pairing+tlv8";
    if (st[0] == 1)
        r = setup_m1(s, a, b.out, &at);
    else if (st[0] == 3)
        r = setup_m3(s, q, a, &b, &at);
    else if (st[0] == 5)
        r = setup_m5(s, q, a, &b, &at);
    else {
        tlv_error(a, st[0] + 1u);
        return;
    }
    if (r)
        return;
    tlv_answer(a, b.out, at);
}
