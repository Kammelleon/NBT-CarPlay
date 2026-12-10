/* SPDX-License-Identifier: GPL-3.0-only
 * nbt_carplay: lockdown: pairing keys, certificates and the pairing exchange. */

/* Copyright (C) 2026 Valentin Radu */
#include <string.h>
#include <mbedtls/base64.h>
#include <mbedtls/oid.h>
#include "plugins/carplay/carplay.h"
#include "plugins/carplay/link/lockdown/lockdown.h"
#include "core/contract/ram3_phone.h"
#include "plugins/carplay/link/lockdown/session.h"

struct pair_state g_pair;

static int get_text(const char* name, char* out, unsigned size)
{
    const int n = state_read(name, out, size - 1);
    if (n <= 0)
        return -1;
    out[n] = 0;
    return 0;
}

int pair_load(void)
{
    char done[8];
    return !get_text("pair-host-id", g_pair.host_id, sizeof(g_pair.host_id)) &&
                   !get_text("pair-buid", g_pair.buid, sizeof(g_pair.buid)) &&
                   !get_text("pair-root-key.pem", g_pair.root_key, sizeof(g_pair.root_key)) &&
                   !get_text("pair-root-cert.pem", g_pair.root_cert, sizeof(g_pair.root_cert)) &&
                   !get_text("pair-done", done, sizeof(done))
               ? 0
               : -1;
}

static void uuid(char* out)
{
    unsigned char r[16];
    cp_random(r, sizeof(r));
    r[6] = (unsigned char)((r[6] & 0x0f) | 0x40);
    r[8] = (unsigned char)((r[8] & 0x3f) | 0x80);
    sprintf(out, "%02X%02X%02X%02X-%02X%02X-%02X%02X-%02X%02X-%02X%02X%02X%02X%02X%02X", r[0], r[1], r[2], r[3], r[4],
            r[5], r[6], r[7], r[8], r[9], r[10], r[11], r[12], r[13], r[14], r[15]);
}

/* subject's key signed by the root key; ca = the root's own; ski = with a subject key identifier */
static int make_cert(mbedtls_pk_context* subject, mbedtls_pk_context* root, int ca, int ski, char* pem, unsigned size)
{
    mbedtls_x509write_cert crt;
    static const unsigned char serial[1] = {0};
    static const unsigned char bc_ca[] = {0x30, 0x03, 0x01, 0x01, 0xff}, bc_leaf[] = {0x30, 0x00};
    static const unsigned char ku[] = {0x03, 0x02, 0x05, 0xa0};
    int r;
    mbedtls_x509write_crt_init(&crt);
    mbedtls_x509write_crt_set_version(&crt, MBEDTLS_X509_CRT_VERSION_3);
    mbedtls_x509write_crt_set_md_alg(&crt, MBEDTLS_MD_SHA256);
    mbedtls_x509write_crt_set_subject_key(&crt, subject);
    mbedtls_x509write_crt_set_issuer_key(&crt, root);
    r = mbedtls_x509write_crt_set_serial_raw(&crt, (unsigned char*)serial, 1);
    if (!r)
        r = mbedtls_x509write_crt_set_validity(&crt, "20260101000000", "20360101000000");
    if (!r)
        r = mbedtls_x509write_crt_set_extension(&crt, MBEDTLS_OID_BASIC_CONSTRAINTS,
                                                MBEDTLS_OID_SIZE(MBEDTLS_OID_BASIC_CONSTRAINTS), 1,
                                                ca ? bc_ca : bc_leaf, ca ? sizeof(bc_ca) : sizeof(bc_leaf));
    if (!r && ski) {
        unsigned char der[600], v[22];
        unsigned char* end = der + sizeof(der);
        const int n = mbedtls_pk_write_pubkey(&end, der, subject);
        if (n <= 0)
            r = -1;
        else {
            v[0] = 0x04;
            v[1] = 20;
            r = mbedtls_sha1(der + sizeof(der) - n, (size_t)n, v + 2);
            if (!r)
                r = mbedtls_x509write_crt_set_extension(&crt, MBEDTLS_OID_SUBJECT_KEY_IDENTIFIER,
                                                        MBEDTLS_OID_SIZE(MBEDTLS_OID_SUBJECT_KEY_IDENTIFIER), 0, v,
                                                        sizeof(v));
        }
    }
    if (!r && !ca)
        r = mbedtls_x509write_crt_set_extension(&crt, MBEDTLS_OID_KEY_USAGE, MBEDTLS_OID_SIZE(MBEDTLS_OID_KEY_USAGE),
                                                1, ku, sizeof(ku));
    if (!r)
        r = mbedtls_x509write_crt_pem(&crt, (unsigned char*)pem, size, cp_rng, 0);
    mbedtls_x509write_crt_free(&crt);
    if (r)
        tls_error("certificate", r);
    return r ? -1 : 0;
}

static int gen_key(mbedtls_pk_context* k, char* pem, unsigned size)
{
    const long long t0 = ms_now();
    int r = mbedtls_pk_setup(k, mbedtls_pk_info_from_type(MBEDTLS_PK_RSA));
    if (!r)
        r = mbedtls_rsa_gen_key(mbedtls_pk_rsa(*k), cp_rng, 0, 2048, 65537);
    if (!r && pem)
        r = mbedtls_pk_write_key_pem(k, (unsigned char*)pem, size);
    if (r)
        tls_error("RSA key", r);
    else
        say("pair: RSA-2048 key made in %lld ms", ms_now() - t0);
    return r ? -1 : 0;
}

static void put_text(const char* name, const char* text)
{
    state_write(name, text, (unsigned)strlen(text));
}

static int stored_key(mbedtls_pk_context* k, const char* name, char* pem, unsigned size)
{
    if (!get_text(name, pem, size)) {
        if (!mbedtls_pk_parse_key(k, (const unsigned char*)pem, strlen(pem) + 1, 0, 0, cp_rng, 0)) {
            say("pair: %s from the state directory", name);
            return 0;
        }
        say("pair: %s in the state directory cannot be read: a new one", name);
        mbedtls_pk_free(k);
        mbedtls_pk_init(k);
    }
    if (gen_key(k, pem, size))
        return -1;
    put_text(name, pem);
    return 0;
}

static int pair_make(const char* device_pem)
{
    mbedtls_pk_context root, host, device;
    int r = -1;
    mbedtls_pk_init(&root);
    mbedtls_pk_init(&host);
    mbedtls_pk_init(&device);
    if (mbedtls_pk_parse_public_key(&device, (const unsigned char*)device_pem, strlen(device_pem) + 1)) {
        say("pair: the iPhone's key could not be read");
        goto out;
    }
    /* the certificates are signed anew each time (milliseconds; the device's hangs on this iPhone's key) */
    if (stored_key(&root, "pair-root-key.pem", g_pair.root_key, sizeof(g_pair.root_key)) ||
        stored_key(&host, "pair-host-key.pem", g_pair.host_key, sizeof(g_pair.host_key)) ||
        make_cert(&root, &root, 1, 0, g_pair.root_cert, sizeof(g_pair.root_cert)) ||
        make_cert(&host, &root, 0, 0, g_pair.host_cert, sizeof(g_pair.host_cert)) ||
        make_cert(&device, &root, 0, 1, g_pair.device_cert, sizeof(g_pair.device_cert)))
        goto out;
    if (get_text("pair-host-id", g_pair.host_id, sizeof(g_pair.host_id)) || strlen(g_pair.host_id) != 36) {
        uuid(g_pair.host_id);
        put_text("pair-host-id", g_pair.host_id);
    }
    r = 0;
out:
    mbedtls_pk_free(&root);
    mbedtls_pk_free(&host);
    mbedtls_pk_free(&device);
    return r;
}

static void strip_space(char* s)
{
    char* d = s;
    for (; *s; ++s)
        if (*s != '\n' && *s != '\r' && *s != '\t' && *s != ' ')
            *d++ = *s;
    *d = 0;
}

static void pem_base64(const char* pem, char* out, unsigned size)
{
    size_t n = 0;
    if (mbedtls_base64_encode((unsigned char*)out, size, &n, (const unsigned char*)pem, strlen(pem)))
        n = 0;
    out[n] = 0;
}

int lockdown_connect(struct stream* s)
{
    memset(s, 0, sizeof(*s));
    s->c = mux_tcp_open(0, LOCKDOWN_PORT);
    return s->c ? 0 : -1;
}

static char pair_value[4096], pair_body[16384];   /* a value of the iPhone's answer; our request */

static void make_buid(void)
{
    if (!g_pair.buid[0] && (get_text("pair-buid", g_pair.buid, sizeof(g_pair.buid)) || strlen(g_pair.buid) != 36)) {
        uuid(g_pair.buid);
        put_text("pair-buid", g_pair.buid);
    }
}

/* our BUID to the iPhone, then its public key into device_pem: 0 = there, -1 = not */
static int read_device_key(struct stream* s, char* device_pem, unsigned pem_size)
{
    size_t n = 0;
    if (lockdown_connect(s))
        return -1;
    snprintf(pair_body, sizeof(pair_body),
             "<key>Request</key>\n<string>SetValue</string>\n<key>Key</key>\n<string>UntrustedHostBUID</string>\n"
             "<key>Value</key>\n<string>%s</string>\n",
             g_pair.buid);
    if (lockdown_request(s, pair_body))
        return -1;
    if (lockdown_request(s, "<key>Request</key>\n<string>GetValue</string>\n<key>Key</key>\n"
                            "<string>DevicePublicKey</string>\n") ||
        !plist_value(g_answer, "Value", pair_value, sizeof(pair_value)) || (strip_space(pair_value), 0) ||
        mbedtls_base64_decode((unsigned char*)device_pem, pem_size - 1, &n, (const unsigned char*)pair_value,
                              strlen(pair_value))) {
        say("pair: no DevicePublicKey");
        cp_fail(CP_R_PAIR_FAIL);
        return -1;
    }
    device_pem[n] = 0;
    mux_tcp_close(s->c);
    return 0;
}

static void make_pair_request(void)
{
    static char dev64[3000], host64[3000], root64[3000];
    pem_base64(g_pair.device_cert, dev64, sizeof(dev64));
    pem_base64(g_pair.host_cert, host64, sizeof(host64));
    pem_base64(g_pair.root_cert, root64, sizeof(root64));
    snprintf(pair_body, sizeof(pair_body),
             "<key>PairRecord</key>\n<dict>\n<key>DeviceCertificate</key>\n<data>%s</data>\n"
             "<key>HostCertificate</key>\n<data>%s</data>\n<key>HostID</key>\n<string>%s</string>\n"
             "<key>RootCertificate</key>\n<data>%s</data>\n<key>SystemBUID</key>\n<string>%s</string>\n</dict>\n"
             "<key>Request</key>\n<string>Pair</string>\n<key>ProtocolVersion</key>\n<string>2</string>\n"
             "<key>PairingOptions</key>\n<dict>\n<key>ExtendedPairingErrors</key>\n<true/>\n</dict>\n",
             dev64, host64, g_pair.host_id, root64, g_pair.buid);
}

static void save_pair_record(void)
{
    say("pair: paired");
    cp_phase(PH_PAIRED);
    flag_clear(RAM3_CARPLAY_TRUST);
    put_text("pair-host-id", g_pair.host_id);
    put_text("pair-buid", g_pair.buid);
    put_text("pair-root-key.pem", g_pair.root_key);
    put_text("pair-root-cert.pem", g_pair.root_cert);
    put_text("pair-host-key.pem", g_pair.host_key);
    put_text("pair-host-cert.pem", g_pair.host_cert);
    put_text("pair-device-cert.pem", g_pair.device_cert);
    if (plist_value(g_answer, "EscrowBag", pair_value, sizeof(pair_value))) {
        strip_space(pair_value);
        put_text("pair-escrow.b64", pair_value);
    }
    put_text("pair-done", "1\n");
}

/* the Pair request again each second until "Trust" is answered: 0 = paired, -1 = refused, failed or over */
static int ask_until_trusted(struct stream* s, long long until)
{
    unsigned tries = 0;
    while (ms_now() < until && !g_stop) {
        cp_stuck(ms_now());   /* a line after 30 and 90 s of this wait: iap2_run, which says it otherwise, runs later */
        /* one connection or request that fails ends the whole wait, long before the 2 minutes */
        ++tries;
        if (lockdown_connect(s)) {
            say("pair: the wait for \"Trust\" ends %lld s after the question: port %u could not be opened "
                "(attempt %u)", (ms_now() - (until - 120000)) / 1000, (unsigned)LOCKDOWN_PORT, tries);
            break;
        }
        if (lockdown_request(s, pair_body)) {
            say("pair: the wait for \"Trust\" ends %lld s after the question: the Pair request got no answer "
                "(attempt %u)", (ms_now() - (until - 120000)) / 1000, tries);
            break;
        }
        mux_tcp_close(s->c);
        if (!plist_value(g_answer, "Error", pair_value, sizeof(pair_value))) {
            save_pair_record();
            return 0;
        }
        if (strcmp(pair_value, "PairingDialogResponsePending")) {
            say("pair: refused: %s", pair_value);
            cp_fail(CP_R_PAIR_REFUSED);
            break;
        }
        sleep_ms(1000);
    }
    return -1;
}

/* "Trust": until it is answered, Pair says PairingDialogResponsePending; asked again (a new connection each time)
 * for up to 2 minutes */
static int pair(void)
{
    struct stream s;
    static char device_pem[2048];
    long long until;
    make_buid();
    if (read_device_key(&s, device_pem, sizeof(device_pem)))
        return -1;
    say("pair: making the pair record (two RSA-2048 keys, made once and kept)");
    if (pair_make(device_pem)) {
        cp_fail(CP_R_PAIR_FAIL);
        return -1;
    }
    make_pair_request();
    say("pair: asking the iPhone (answer \"Trust\" on it, with the passcode if it asks)");
    flag_set(RAM3_CARPLAY_TRUST, 0);
    cp_phase(PH_TRUST_ASKED);
    cp_step(STEP_TRUST, "Tap Trust on the iPhone");   /* until the link's stage (link/iap2/iap2.c) */
    until = ms_now() + 120000;
    if (!ask_until_trusted(&s, until))
        return 0;
    flag_clear(RAM3_CARPLAY_TRUST);
    if (ms_now() >= until) {
        say("pair: no answer on the iPhone within 2 minutes");
        cp_fail(CP_R_TRUST_TIMEOUT);
    }
    return -1;
}

/* pair() with how long it took: a line, and pair_ms of the summary */
int pair_timed(void)
{
    const long long began = ms_now();
    const int r = pair();
    cp_pair_time(ms_now() - began);
    say("pair: %s after %lld ms", r ? "not paired" : "done", ms_now() - began);
    return r;
}

int pair_identity(mbedtls_x509_crt* cert, mbedtls_pk_context* key)
{
    int r = mbedtls_x509_crt_parse(cert, (const unsigned char*)g_pair.root_cert, strlen(g_pair.root_cert) + 1);
    if (!r)
        r = mbedtls_pk_parse_key(key, (const unsigned char*)g_pair.root_key, strlen(g_pair.root_key) + 1, 0, 0, cp_rng,
                                 0);
    if (r) {
        tls_error("pair record", r);
        cp_fail(CP_R_TLS_FAIL);
    }
    return r ? -1 : 0;
}
