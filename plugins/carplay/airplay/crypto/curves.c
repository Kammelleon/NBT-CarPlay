/* SPDX-License-Identifier: GPL-3.0-only
 * nbt_carplay: the cryptography AirPlay uses, Ed25519 and X25519. */

/* Copyright (C) 2026 Valentin Radu */
#include <string.h>
#include <monocypher.h>
#include <monocypher-ed25519.h>
#include "plugins/carplay/carplay.h"
#include "plugins/carplay/airplay/crypto/crypto.h"

void ed25519_keys(const unsigned char seed[32], unsigned char secret[64], unsigned char pub[32])
{
    unsigned char s[32];
    memcpy(s, seed, 32);   /* Monocypher wipes the seed it gets */
    crypto_ed25519_key_pair(secret, pub, s);
}

void ed25519_sign(unsigned char sig[64], const unsigned char secret[64], const unsigned char* msg, unsigned n)
{
    crypto_ed25519_sign(sig, secret, msg, n);
}

int ed25519_verify(const unsigned char sig[64], const unsigned char pub[32], const unsigned char* msg, unsigned n)
{
    return crypto_ed25519_check(sig, pub, msg, n) ? -1 : 0;
}

void x25519_keys(unsigned char secret[32], unsigned char pub[32])
{
    cp_random(secret, 32);
    crypto_x25519_public_key(pub, secret);
}

void x25519_shared(unsigned char out[32], const unsigned char secret[32], const unsigned char peer[32])
{
    crypto_x25519(out, secret, peer);
}
