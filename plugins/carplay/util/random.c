/* SPDX-License-Identifier: GPL-3.0-only
 * nbt_carplay: random numbers from the entropy source. */

/* Copyright (C) 2026 Valentin Radu */
#include <pthread.h>
#include <stdlib.h>
#include <mbedtls/ctr_drbg.h>
#include "plugins/carplay/carplay.h"
#include "plugins/carplay/util/util.h"
#include "plugins/carplay/util/log_state.h"

static mbedtls_entropy_context g_entropy;
static mbedtls_ctr_drbg_context g_drbg;
static pthread_mutex_t g_rng = PTHREAD_MUTEX_INITIALIZER;

int cp_random_init(void)
{
    mbedtls_entropy_init(&g_entropy);
    mbedtls_ctr_drbg_init(&g_drbg);
    return mbedtls_ctr_drbg_seed(&g_drbg, mbedtls_entropy_func, &g_entropy, (const unsigned char*)"nbt-carplay", 11)
               ? -1
               : 0;
}

int cp_rng(void* ctx, unsigned char* out, size_t n)
{
    int r;
    (void)ctx;
    pthread_mutex_lock(&g_rng);
    r = 0;
    while (n && !r) {   /* the DRBG gives at most MBEDTLS_CTR_DRBG_MAX_REQUEST bytes per call */
        const size_t k = n > 1024 ? 1024 : n;
        r = mbedtls_ctr_drbg_random(&g_drbg, out, k);
        out += k;
        n -= k;
    }
    pthread_mutex_unlock(&g_rng);
    return r;
}

void cp_random(void* out, size_t n)
{
    if (cp_rng(0, (unsigned char*)out, n)) {
        say("random: the generator failed");
        cp_summary(CP_R_RANDOM_FAILED, -1);   /* the log's last line also on this end */
        abort();
    }
}

unsigned cp_rand32(void)
{
    unsigned v;
    cp_random(&v, sizeof(v));
    return v;
}
