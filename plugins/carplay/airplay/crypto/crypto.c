/* SPDX-License-Identifier: GPL-3.0-only
 * nbt_carplay: the cryptography AirPlay uses, hashes and ciphers. */

/* Copyright (C) 2026 Valentin Radu */
#include <string.h>
#include <mbedtls/aes.h>
#include <mbedtls/chachapoly.h>
#include <mbedtls/hkdf.h>
#include <mbedtls/md.h>
#include <mbedtls/sha1.h>
#include <mbedtls/sha256.h>
#include <mbedtls/sha512.h>
#include "plugins/carplay/carplay.h"
#include "plugins/carplay/airplay/crypto/crypto.h"

void hkdf512(const unsigned char* ikm, unsigned ikmn, const char* salt, const char* info, unsigned char* out,
             unsigned outn)
{
    mbedtls_hkdf(mbedtls_md_info_from_type(MBEDTLS_MD_SHA512), (const unsigned char*)salt, strlen(salt), ikm, ikmn,
                 (const unsigned char*)info, strlen(info), out, outn);
}

int aead_seal(const unsigned char key[32], const unsigned char nonce[12], const unsigned char* aad, unsigned aadn,
              const unsigned char* in, unsigned n, unsigned char* out)
{
    mbedtls_chachapoly_context c;
    int r;
    mbedtls_chachapoly_init(&c);
    r = mbedtls_chachapoly_setkey(&c, key);
    if (!r)
        r = mbedtls_chachapoly_encrypt_and_tag(&c, n, nonce, aad, aadn, in, out, out + n);
    mbedtls_chachapoly_free(&c);
    return r ? -1 : 0;
}

int aead_open(const unsigned char key[32], const unsigned char nonce[12], const unsigned char* aad, unsigned aadn,
              const unsigned char* in, unsigned n, unsigned char* out)
{
    mbedtls_chachapoly_context c;
    int r;
    if (n < 16)
        return -1;
    mbedtls_chachapoly_init(&c);
    r = mbedtls_chachapoly_setkey(&c, key);
    if (!r)
        r = mbedtls_chachapoly_auth_decrypt(&c, n - 16, nonce, aad, aadn, in + n - 16, in, out);
    mbedtls_chachapoly_free(&c);
    return r ? -1 : 0;
}

void nonce_label(unsigned char nonce[12], const char* label)
{
    memset(nonce, 0, 12);
    memcpy(nonce + 4, label, strlen(label) < 8 ? strlen(label) : 8);
}

void nonce_counter(unsigned char nonce[12], unsigned long long counter)
{
    memset(nonce, 0, 4);
    put64le(nonce + 4, counter);
}

void sha1_of(unsigned char out[20], const unsigned char* a, unsigned an, const unsigned char* b, unsigned bn)
{
    mbedtls_sha1_context c;
    mbedtls_sha1_init(&c);
    mbedtls_sha1_starts(&c);
    mbedtls_sha1_update(&c, a, an);
    if (bn)
        mbedtls_sha1_update(&c, b, bn);
    mbedtls_sha1_finish(&c, out);
    mbedtls_sha1_free(&c);
}

void sha256_of(unsigned char out[32], const unsigned char* a, unsigned an, const unsigned char* b, unsigned bn)
{
    mbedtls_sha256_context c;
    mbedtls_sha256_init(&c);
    mbedtls_sha256_starts(&c, 0);
    mbedtls_sha256_update(&c, a, an);
    if (bn)
        mbedtls_sha256_update(&c, b, bn);
    mbedtls_sha256_finish(&c, out);
    mbedtls_sha256_free(&c);
}

void sha512_of(unsigned char out[64], const unsigned char* a, unsigned an, const unsigned char* b, unsigned bn)
{
    mbedtls_sha512_context c;
    mbedtls_sha512_init(&c);
    mbedtls_sha512_starts(&c, 0);
    mbedtls_sha512_update(&c, a, an);
    if (bn)
        mbedtls_sha512_update(&c, b, bn);
    mbedtls_sha512_finish(&c, out);
    mbedtls_sha512_free(&c);
}

int aes128_ctr(const unsigned char key[16], const unsigned char iv[16], const unsigned char* in, unsigned n,
               unsigned char* out)
{
    mbedtls_aes_context c;
    unsigned char counter[16], block[16];
    size_t off = 0;
    int r;
    memcpy(counter, iv, 16);
    mbedtls_aes_init(&c);
    r = mbedtls_aes_setkey_enc(&c, key, 128);
    if (!r)
        r = mbedtls_aes_crypt_ctr(&c, n, &off, counter, block, in, out);
    mbedtls_aes_free(&c);
    return r ? -1 : 0;
}
