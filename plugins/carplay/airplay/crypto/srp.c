/* SPDX-License-Identifier: GPL-3.0-only
 * nbt_carplay: the cryptography AirPlay uses, SRP-6a for pair-setup. */

/* Copyright (C) 2026 Valentin Radu */
#include <stdio.h>
#include <string.h>
#include <mbedtls/bignum.h>
#include <mbedtls/constant_time.h>
#include <mbedtls/platform_util.h>
#include <mbedtls/sha512.h>
#include "plugins/carplay/carplay.h"
#include "plugins/carplay/airplay/crypto/crypto.h"

static const char N_HEX[] =
    "FFFFFFFFFFFFFFFFC90FDAA22168C234C4C6628B80DC1CD129024E088A67CC74020BBEA63B139B22514A08798E3404DDEF9519B3CD3A431B"
    "302B0A6DF25F14374FE1356D6D51C245E485B576625E7EC6F44C42E9A637ED6B0BFF5CB6F406B7EDEE386BFB5A899FA5AE9F24117C4B1FE6"
    "49286651ECE45B3DC2007CB8A163BF0598DA48361C55D39A69163FA8FD24CF5F83655D23DCA3AD961C62F356208552BB9ED529077096966D"
    "670C354E4ABC9804F1746C08CA18217C32905E462E36CE3BE39E772C180E86039B2783A2EC07A28FB5C55DF06F4C52C9DE2BCBF695581718"
    "3995497CEA956AE515D2261898FA051015728E5A8AAAC42DAD33170D04507A33A85521ABDF1CBA64ECFB850458DBEF0A8AEA71575D060C7D"
    "B3970F85A6E1E4C7ABF5AE8CDB0933D71E8C94E04A25619DCEE3D2261AD2EE6BF12FFA06D98A0864D87602733EC86A64521F2B18177B200C"
    "BBE117577A615D6C770988C0BAD946E208E24FA074E5AB3143DB5BFCE0FD108E4B82D120A93AD2CAFFFFFFFFFFFFFFFF";

#define SRP_BYTES 384

static void sha512_start(mbedtls_sha512_context* c)
{
    mbedtls_sha512_init(c);
    mbedtls_sha512_starts(c, 0);
}

static void sha512_end(mbedtls_sha512_context* c, unsigned char out[64])
{
    mbedtls_sha512_finish(c, out);
    mbedtls_sha512_free(c);
}

struct start_numbers {
    mbedtls_mpi N, g, x, v, b, k, t, B;
};

/* h: the hash of the salt and of the hash of user, ":" and password */
static void password_hash(mbedtls_sha512_context* c, const struct srp* s, const char* user, const char* password,
                          unsigned char h[64])
{
    sha512_start(c);
    mbedtls_sha512_update(c, (const unsigned char*)user, strlen(user));
    mbedtls_sha512_update(c, (const unsigned char*)":", 1);
    mbedtls_sha512_update(c, (const unsigned char*)password, strlen(password));
    sha512_end(c, h);
    sha512_start(c);
    mbedtls_sha512_update(c, s->salt, sizeof(s->salt));
    mbedtls_sha512_update(c, h, 64);
    sha512_end(c, h);
}

/* k = H(N | pad(g)); r: the result so far, returned with this step's */
static int multiplier(int r, struct start_numbers* m, mbedtls_sha512_context* c, unsigned char h[64],
                      unsigned char nb[SRP_BYTES], unsigned char gb[SRP_BYTES])
{
    if (!r)
        r = mbedtls_mpi_write_binary(&m->N, nb, SRP_BYTES);
    if (!r)
        r = mbedtls_mpi_write_binary(&m->g, gb, SRP_BYTES);
    sha512_start(c);
    mbedtls_sha512_update(c, nb, SRP_BYTES);
    mbedtls_sha512_update(c, gb, SRP_BYTES);
    sha512_end(c, h);
    if (!r)
        r = mbedtls_mpi_read_binary(&m->k, h, 64);
    return r;
}

/* B = (k v + g^b) mod N, written to s with v */
static int public_key(int r, struct start_numbers* m, struct srp* s)
{
    if (!r)
        r = mbedtls_mpi_read_binary(&m->b, s->b, sizeof(s->b));
    if (!r)
        r = mbedtls_mpi_exp_mod(&m->t, &m->g, &m->b, &m->N, 0);
    if (!r)
        r = mbedtls_mpi_mul_mpi(&m->B, &m->k, &m->v);
    if (!r)
        r = mbedtls_mpi_add_mpi(&m->B, &m->B, &m->t);
    if (!r)
        r = mbedtls_mpi_mod_mpi(&m->B, &m->B, &m->N);
    if (!r)
        r = mbedtls_mpi_write_binary(&m->B, s->B, SRP_BYTES);
    if (!r)
        r = mbedtls_mpi_write_binary(&m->v, s->v, SRP_BYTES);
    return r;
}

static void start_numbers_init(struct start_numbers* m)
{
    mbedtls_mpi_init(&m->N);
    mbedtls_mpi_init(&m->g);
    mbedtls_mpi_init(&m->x);
    mbedtls_mpi_init(&m->v);
    mbedtls_mpi_init(&m->b);
    mbedtls_mpi_init(&m->k);
    mbedtls_mpi_init(&m->t);
    mbedtls_mpi_init(&m->B);
}

static void start_numbers_free(struct start_numbers* m)
{
    mbedtls_mpi_free(&m->N);
    mbedtls_mpi_free(&m->g);
    mbedtls_mpi_free(&m->x);
    mbedtls_mpi_free(&m->v);
    mbedtls_mpi_free(&m->b);
    mbedtls_mpi_free(&m->k);
    mbedtls_mpi_free(&m->t);
    mbedtls_mpi_free(&m->B);
}

int srp_start(struct srp* s, const char* user, const char* password)
{
    struct start_numbers m;
    mbedtls_sha512_context c;
    unsigned char h[64], nb[SRP_BYTES], gb[SRP_BYTES];
    int r;
    snprintf(s->user, sizeof(s->user), "%s", user);
    cp_random(s->salt, sizeof(s->salt));
    cp_random(s->b, sizeof(s->b));
    start_numbers_init(&m);
    r = mbedtls_mpi_read_string(&m.N, 16, N_HEX);
    if (!r)
        r = mbedtls_mpi_lset(&m.g, 5);
    password_hash(&c, s, user, password, h);
    if (!r)
        r = mbedtls_mpi_read_binary(&m.x, h, 64);
    if (!r)
        r = mbedtls_mpi_exp_mod(&m.v, &m.g, &m.x, &m.N, 0);
    r = multiplier(r, &m, &c, h, nb, gb);
    r = public_key(r, &m, s);
    start_numbers_free(&m);
    mbedtls_platform_zeroize(h, sizeof(h));   /* the last hash: k, but x (from the PIN) was in it before */
    return r ? -1 : 0;
}

struct verify_numbers {
    mbedtls_mpi N, a, v, u, b, S, t;
};

static void verify_numbers_init(struct verify_numbers* m)
{
    mbedtls_mpi_init(&m->N);
    mbedtls_mpi_init(&m->a);
    mbedtls_mpi_init(&m->v);
    mbedtls_mpi_init(&m->u);
    mbedtls_mpi_init(&m->b);
    mbedtls_mpi_init(&m->S);
    mbedtls_mpi_init(&m->t);
}

static void verify_numbers_free(struct verify_numbers* m)
{
    mbedtls_mpi_free(&m->N);
    mbedtls_mpi_free(&m->a);
    mbedtls_mpi_free(&m->v);
    mbedtls_mpi_free(&m->u);
    mbedtls_mpi_free(&m->b);
    mbedtls_mpi_free(&m->S);
    mbedtls_mpi_free(&m->t);
}

/* S = (A v^u)^b mod N into sb (*sn bytes), N into nb; pa: A padded to SRP_BYTES */
static int premaster(struct verify_numbers* m, const struct srp* s, mbedtls_sha512_context* c,
                     const unsigned char pa[SRP_BYTES], unsigned char sb[SRP_BYTES], unsigned* sn,
                     unsigned char nb[SRP_BYTES])
{
    unsigned char h[64];
    int r = mbedtls_mpi_read_string(&m->N, 16, N_HEX);
    if (!r)
        r = mbedtls_mpi_read_binary(&m->a, pa, SRP_BYTES);
    if (!r)
        r = mbedtls_mpi_mod_mpi(&m->t, &m->a, &m->N);
    if (!r && mbedtls_mpi_cmp_int(&m->t, 0) == 0)
        r = -1;   /* A mod N = 0: refused */
    /* u = H(pad(A) | pad(B)) */
    sha512_start(c);
    mbedtls_sha512_update(c, pa, SRP_BYTES);
    mbedtls_sha512_update(c, s->B, SRP_BYTES);
    sha512_end(c, h);
    if (!r)
        r = mbedtls_mpi_read_binary(&m->u, h, 64);
    if (!r)
        r = mbedtls_mpi_read_binary(&m->v, s->v, SRP_BYTES);
    if (!r)
        r = mbedtls_mpi_read_binary(&m->b, s->b, sizeof(s->b));
    if (!r)
        r = mbedtls_mpi_exp_mod(&m->t, &m->v, &m->u, &m->N, 0);
    if (!r)
        r = mbedtls_mpi_mul_mpi(&m->t, &m->t, &m->a);
    if (!r)
        r = mbedtls_mpi_mod_mpi(&m->t, &m->t, &m->N);
    if (!r)
        r = mbedtls_mpi_exp_mod(&m->S, &m->t, &m->b, &m->N, 0);
    *sn = (unsigned)mbedtls_mpi_size(&m->S);
    if (!r)
        r = mbedtls_mpi_write_binary(&m->S, sb, *sn);
    if (!r)
        r = mbedtls_mpi_write_binary(&m->N, nb, SRP_BYTES);
    return r;
}

static const unsigned char* skip_leading_zeros(const unsigned char* p, unsigned* n)
{
    while (*n > 1 && !*p) {
        ++p;
        --*n;
    }
    return p;
}

/* checks the client's proof M1 and writes ours to M2; K is cleared when M1 is wrong */
static int proofs(const struct srp* s, mbedtls_sha512_context* c, const unsigned char pa[SRP_BYTES],
                  const unsigned char nb[SRP_BYTES], const unsigned char* M1, unsigned char K[64], unsigned char M2[64])
{
    unsigned char hn[64], hg[64], hu[64], m[64];
    const unsigned char five = 5;
    const unsigned char *ua, *ub;
    unsigned i, uan = SRP_BYTES, ubn = SRP_BYTES;
    sha512_of(hn, nb, SRP_BYTES, 0, 0);
    sha512_of(hg, &five, 1, 0, 0);
    for (i = 0; i < 64; ++i)
        hn[i] ^= hg[i];
    sha512_of(hu, (const unsigned char*)s->user, (unsigned)strlen(s->user), 0, 0);
    /* Apple HAP / AirPlay SRP-6a: u uses 384-byte padded A and B above, while M1, M2 and the wire T_KEY strip leading
     * zero bytes */
    ua = skip_leading_zeros(pa, &uan);
    ub = skip_leading_zeros(s->B, &ubn);
    sha512_start(c);
    mbedtls_sha512_update(c, hn, 64);
    mbedtls_sha512_update(c, hu, 64);
    mbedtls_sha512_update(c, s->salt, sizeof(s->salt));
    mbedtls_sha512_update(c, ua, uan);
    mbedtls_sha512_update(c, ub, ubn);
    mbedtls_sha512_update(c, K, 64);
    sha512_end(c, m);
    if (mbedtls_ct_memcmp(m, M1, 64)) {   /* constant time: no timing hint about the right proof */
        mbedtls_platform_zeroize(K, 64);
        return -1;
    }
    sha512_start(c);
    mbedtls_sha512_update(c, ua, uan);
    mbedtls_sha512_update(c, M1, 64);
    mbedtls_sha512_update(c, K, 64);
    sha512_end(c, M2);
    return 0;
}

int srp_verify(struct srp* s, const unsigned char* A, unsigned An, const unsigned char* M1, unsigned M1n,
               unsigned char K[64], unsigned char M2[64])
{
    struct verify_numbers m;
    mbedtls_sha512_context c;
    unsigned char pa[SRP_BYTES], sb[SRP_BYTES], nb[SRP_BYTES];
    unsigned sn;
    int r;
    if (An == 0 || An > SRP_BYTES || M1n != 64)
        return -1;
    memset(pa, 0, sizeof(pa));
    memcpy(pa + SRP_BYTES - An, A, An);
    verify_numbers_init(&m);
    r = premaster(&m, s, &c, pa, sb, &sn, nb);
    verify_numbers_free(&m);
    if (r) {
        mbedtls_platform_zeroize(sb, sizeof(sb));
        return -1;
    }
    sha512_of(K, sb, sn, 0, 0);
    mbedtls_platform_zeroize(sb, sizeof(sb));   /* S, the premaster secret */
    return proofs(s, &c, pa, nb, M1, K, M2);
}
