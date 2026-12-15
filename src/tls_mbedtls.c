/* SPDX-License-Identifier: GPL-3.0-only */
#include "rtaa/tls.h"
#include <string.h>
#include <limits.h>
#include <stdio.h>
#include <mbedtls/ssl.h>
#include <mbedtls/x509_crt.h>
#include <mbedtls/oid.h>
#include <mbedtls/ssl_ciphersuites.h>
#include <mbedtls/pk.h>
#include <mbedtls/sha256.h>
#include <mbedtls/platform_util.h>
#include <mbedtls/version.h>

#if MBEDTLS_VERSION_NUMBER < 0x021c0000 || MBEDTLS_VERSION_NUMBER >= 0x03000000
#error "rt-androidauto currently requires mbedTLS 2.28.x headers and matching libraries"
#endif

#define QUEUE_SIZE (RTAA_FRAME_MAX * 2u)
bool rtaa_tls_expired(const rtaa_tls_diagnostics *info)
{
    return info && info->verify_flags != UINT32_MAX &&
           (info->verify_flags & MBEDTLS_X509_BADCERT_EXPIRED);
}
bool rtaa_tls_not_yet_valid(const rtaa_tls_diagnostics *info)
{
    return info && info->verify_flags != UINT32_MAX &&
           (info->verify_flags & MBEDTLS_X509_BADCERT_FUTURE);
}
void rtaa_secure_clear(void *data, size_t size)
{
    if (data && size)
        mbedtls_platform_zeroize(data, size);
}
static const uint8_t gal_root_sha256[32] = {
    0x49, 0xe5, 0x2e, 0xfc, 0x13, 0xad, 0x2e, 0xd0, 0x9f, 0x20, 0x4c, 0x3b, 0x10, 0x69, 0x8b, 0xd8,
    0x4b, 0xb7, 0x10, 0x5f, 0x51, 0x05, 0x58, 0xaa, 0x14, 0xb8, 0x11, 0x9a, 0x5c, 0x4a, 0xd1, 0x7f
};
static const int android_auto_ciphersuites[] = {
#if defined(MBEDTLS_KEY_EXCHANGE_ECDHE_RSA_ENABLED) && defined(MBEDTLS_AES_C) && \
    defined(MBEDTLS_GCM_C)
    MBEDTLS_TLS_ECDHE_RSA_WITH_AES_128_GCM_SHA256, MBEDTLS_TLS_ECDHE_RSA_WITH_AES_256_GCM_SHA384,
#endif
#if defined(MBEDTLS_KEY_EXCHANGE_ECDHE_ECDSA_ENABLED) && defined(MBEDTLS_AES_C) && \
    defined(MBEDTLS_GCM_C)
    MBEDTLS_TLS_ECDHE_ECDSA_WITH_AES_128_GCM_SHA256,
    MBEDTLS_TLS_ECDHE_ECDSA_WITH_AES_256_GCM_SHA384,
#endif
    0
};
struct rtaa_tls
{
    rtaa_tls_config config;
    mbedtls_ssl_context ssl;
    mbedtls_ssl_config conf;
    mbedtls_x509_crt certificate, ca;
    mbedtls_pk_context key;
    uint8_t input[QUEUE_SIZE], output[QUEUE_SIZE];
    size_t input_size, output_size;
    bool ready, failed, legacy_pin;
    int last_error;
};
size_t rtaa_tls_storage_size(void)
{
    return sizeof(rtaa_tls);
}
static int send_bytes(void *ctx, const unsigned char *p, size_t size)
{
    rtaa_tls *t = ctx;
    if (size > sizeof(t->output) - t->output_size)
        return MBEDTLS_ERR_SSL_INTERNAL_ERROR;
    memcpy(t->output + t->output_size, p, size);
    t->output_size += size;
    return (int)size;
}
static int receive_bytes(void *ctx, unsigned char *p, size_t size)
{
    rtaa_tls *t = ctx;
    if (!t->input_size)
        return MBEDTLS_ERR_SSL_WANT_READ;
    if (size > t->input_size)
        size = t->input_size;
    memcpy(p, t->input, size);
    t->input_size -= size;
    memmove(t->input, t->input + size, t->input_size);
    return (int)size;
}
static bool name_has_organization(const mbedtls_x509_name *name, const char *expected)
{
    size_t expected_size = strlen(expected);
    for (const mbedtls_x509_name *item = name; item; item = item->next)
    {
        if (item->oid.len == MBEDTLS_OID_SIZE(MBEDTLS_OID_AT_ORGANIZATION) &&
            !memcmp(item->oid.p, MBEDTLS_OID_AT_ORGANIZATION, item->oid.len) &&
            item->val.len == expected_size && !memcmp(item->val.p, expected, expected_size))
            return true;
    }
    return false;
}
static int verify_peer(void *ctx, mbedtls_x509_crt *crt, int depth, uint32_t *flags)
{
    rtaa_tls *t = ctx;
    if (t->legacy_pin && depth == 0)
    {
        uint8_t hash[32];
        if (!mbedtls_sha256_ret(crt->raw.p, crt->raw.len, hash, 0) &&
            !t->config.peer_fingerprint(t->config.peer_ctx, hash))
            *flags = 0;
        else
            *flags |= MBEDTLS_X509_BADCERT_OTHER;
        return 0;
    }
    if (depth != 0)
        return 0;
    if (t->config.trust_policy == RTAA_TLS_ANDROID_AUTO_CA &&
        (!name_has_organization(&crt->subject, "CarService") ||
         !name_has_organization(&crt->issuer, "Google Automotive Link")))
        *flags |= MBEDTLS_X509_BADCERT_OTHER;
    if (t->config.trust_policy == RTAA_TLS_CERT_PINNING)
    {
        uint8_t hash[32];
        if (mbedtls_sha256_ret(crt->raw.p, crt->raw.len, hash, 0) ||
            t->config.peer_fingerprint(t->config.peer_ctx, hash))
            *flags |= MBEDTLS_X509_BADCERT_OTHER;
    }
    return 0;
}
int rtaa_tls_create(const rtaa_tls_config *c, rtaa_tls **out)
{
    if (!out)
        return RTAA_EINVAL;
    *out = NULL;
    if (!c || !c->memory.allocate || !c->memory.release || !c->random || !c->certificate ||
        !c->certificate_size || !c->private_key || !c->private_key_size)
        return RTAA_EINVAL;
    bool legacy_pin = c->trust_policy == RTAA_TLS_CA_HOSTNAME && c->peer_fingerprint && !c->ca &&
                      !c->ca_size && !c->hostname;
    if (c->trust_policy < RTAA_TLS_CA_HOSTNAME || c->trust_policy > RTAA_TLS_CERT_PINNING ||
        (!legacy_pin && (!c->ca || !c->ca_size)) ||
        (c->trust_policy == RTAA_TLS_CA_HOSTNAME && !legacy_pin &&
         (!c->hostname || !*c->hostname || c->peer_fingerprint)) ||
        (c->trust_policy == RTAA_TLS_ANDROID_AUTO_CA && c->peer_fingerprint) ||
        (c->trust_policy == RTAA_TLS_CERT_PINNING && !c->peer_fingerprint))
        return RTAA_EINVAL;
    rtaa_tls *t = c->memory.allocate(c->memory.ctx, sizeof(*t));
    if (!t)
        return RTAA_EBOUNDS;
    memset(t, 0, sizeof(*t));
    t->config = *c;
    t->legacy_pin = legacy_pin;
    mbedtls_ssl_init(&t->ssl);
    mbedtls_ssl_config_init(&t->conf);
    mbedtls_x509_crt_init(&t->certificate);
    mbedtls_x509_crt_init(&t->ca);
    mbedtls_pk_init(&t->key);
    int rc = mbedtls_x509_crt_parse(&t->certificate, c->certificate, c->certificate_size);
    if (!rc)
        rc = mbedtls_pk_parse_key(&t->key, c->private_key, c->private_key_size, NULL, 0);
    if (!rc)
        rc = mbedtls_pk_check_pair(&t->certificate.pk, &t->key);
    if (!rc)
        rc = mbedtls_ssl_config_defaults(&t->conf, MBEDTLS_SSL_IS_CLIENT,
                                         MBEDTLS_SSL_TRANSPORT_STREAM, MBEDTLS_SSL_PRESET_DEFAULT);
    if (!rc)
    {
        mbedtls_ssl_conf_min_version(&t->conf, MBEDTLS_SSL_MAJOR_VERSION_3,
                                     MBEDTLS_SSL_MINOR_VERSION_3);
        mbedtls_ssl_conf_max_version(&t->conf, MBEDTLS_SSL_MAJOR_VERSION_3,
                                     MBEDTLS_SSL_MINOR_VERSION_3);
        if (c->trust_policy == RTAA_TLS_ANDROID_AUTO_CA)
            mbedtls_ssl_conf_ciphersuites(&t->conf, android_auto_ciphersuites);
        mbedtls_ssl_conf_authmode(&t->conf, c->trust_policy == RTAA_TLS_CA_HOSTNAME
                                                ? MBEDTLS_SSL_VERIFY_REQUIRED
                                                : MBEDTLS_SSL_VERIFY_OPTIONAL);
        mbedtls_ssl_conf_rng(&t->conf, c->random, c->random_ctx);
#if defined(MBEDTLS_SSL_RENEGOTIATION)
        mbedtls_ssl_conf_renegotiation(&t->conf, MBEDTLS_SSL_RENEGOTIATION_DISABLED);
#endif
        if (legacy_pin)
        {
            mbedtls_ssl_conf_ca_chain(&t->conf, &t->certificate, NULL);
            mbedtls_ssl_conf_verify(&t->conf, verify_peer, t);
        }
        else
        {
            rc = mbedtls_x509_crt_parse(&t->ca, c->ca, c->ca_size);
            if (!rc && c->trust_policy == RTAA_TLS_ANDROID_AUTO_CA)
            {
                uint8_t hash[32];
                if (mbedtls_sha256_ret(t->ca.raw.p, t->ca.raw.len, hash, 0) ||
                    memcmp(hash, gal_root_sha256, sizeof(hash)) || !t->ca.ca_istrue)
                    rc = MBEDTLS_ERR_X509_BAD_INPUT_DATA;
            }
            mbedtls_ssl_conf_ca_chain(&t->conf, &t->ca, NULL);
            if (!rc && (c->trust_policy == RTAA_TLS_ANDROID_AUTO_CA ||
                        c->trust_policy == RTAA_TLS_CERT_PINNING))
                mbedtls_ssl_conf_verify(&t->conf, verify_peer, t);
        }
        if (!rc)
            rc = mbedtls_ssl_conf_own_cert(&t->conf, &t->certificate, &t->key);
        if (!rc)
            rc = mbedtls_ssl_setup(&t->ssl, &t->conf);
        if (!rc && c->trust_policy == RTAA_TLS_CA_HOSTNAME)
            rc = mbedtls_ssl_set_hostname(&t->ssl, c->hostname);
        mbedtls_ssl_set_bio(&t->ssl, t, send_bytes, receive_bytes, NULL);
    }
    if (rc)
    {
        rtaa_tls_destroy(t);
        return RTAA_ESECURITY;
    }
    *out = t;
    return RTAA_OK;
}
void rtaa_tls_destroy(rtaa_tls *t)
{
    if (!t)
        return;
    rtaa_allocator memory = t->config.memory;
    mbedtls_ssl_free(&t->ssl);
    mbedtls_ssl_config_free(&t->conf);
    mbedtls_x509_crt_free(&t->certificate);
    mbedtls_x509_crt_free(&t->ca);
    mbedtls_pk_free(&t->key);
    mbedtls_platform_zeroize(t, sizeof(*t));
    memory.release(memory.ctx, t);
}
int rtaa_tls_ingest(rtaa_tls *t, const uint8_t *p, size_t size)
{
    if (!t || (!p && size))
        return RTAA_EINVAL;
    if (t->failed)
        return RTAA_ESTATE;
    if (size > sizeof(t->input) - t->input_size)
    {
        t->failed = true;
        return RTAA_EBOUNDS;
    }
    if (size)
        memcpy(t->input + t->input_size, p, size);
    t->input_size += size;
    return RTAA_OK;
}
int rtaa_tls_output(rtaa_tls *t, uint8_t *p, size_t capacity, size_t *size)
{
    if (!t || !p || !size)
        return RTAA_EINVAL;
    if (capacity < t->output_size)
        return RTAA_EBOUNDS;
    *size = t->output_size;
    memcpy(p, t->output, *size);
    t->output_size = 0;
    return RTAA_OK;
}
int rtaa_tls_handshake(rtaa_tls *t)
{
    if (!t || t->failed)
        return RTAA_ESTATE;
    int rc = mbedtls_ssl_handshake(&t->ssl);
    if (!rc)
    {
        if (t->config.trust_policy != RTAA_TLS_CA_HOSTNAME &&
            mbedtls_ssl_get_verify_result(&t->ssl) != 0)
        {
            t->last_error = MBEDTLS_ERR_X509_CERT_VERIFY_FAILED;
            t->failed = true;
            return RTAA_ESECURITY;
        }
        t->ready = true;
        t->last_error = 0;
        return RTAA_OK;
    }
    if (rc == MBEDTLS_ERR_SSL_WANT_READ || rc == MBEDTLS_ERR_SSL_WANT_WRITE)
        return RTAA_AGAIN;
    t->last_error = rc;
    t->failed = true;
    return RTAA_ESECURITY;
}
int rtaa_tls_encrypt(rtaa_tls *t, const uint8_t *p, size_t size)
{
    if (!t || !p || !size || size > RTAA_PLAIN_MAX)
        return RTAA_EINVAL;
    if (!t->ready || t->failed)
        return RTAA_ESTATE;
    int rc = mbedtls_ssl_write(&t->ssl, p, size);
    if (rc != (int)size)
    {
        t->failed = true;
        return RTAA_ESECURITY;
    }
    return RTAA_OK;
}
int rtaa_tls_decrypt(rtaa_tls *t, uint8_t *p, size_t capacity, size_t *size)
{
    if (!t || !p || !size || !capacity || capacity > INT_MAX)
        return RTAA_EINVAL;
    *size = 0;
    if (!t->ready || t->failed)
        return RTAA_ESTATE;
    int rc = mbedtls_ssl_read(&t->ssl, p, capacity);
    if (rc > 0)
    {
        *size = (size_t)rc;
        return RTAA_OK;
    }
    if (rc == MBEDTLS_ERR_SSL_WANT_READ || rc == MBEDTLS_ERR_SSL_WANT_WRITE)
        return RTAA_AGAIN;
    t->failed = true;
    return RTAA_ESECURITY;
}
bool rtaa_tls_ready(const rtaa_tls *t)
{
    return t && t->ready && !t->failed;
}
static void format_date(char output[24], const mbedtls_x509_time *value)
{
    snprintf(output, 24, "%04d-%02d-%02dT%02d:%02d:%02dZ", value->year, value->mon, value->day,
             value->hour, value->min, value->sec);
}
int rtaa_tls_get_diagnostics(const rtaa_tls *t, rtaa_tls_diagnostics *diagnostics)
{
    if (!t || !diagnostics)
        return RTAA_EINVAL;
    memset(diagnostics, 0, sizeof(*diagnostics));
    diagnostics->error_code = t->last_error;
    diagnostics->verify_flags = mbedtls_ssl_get_verify_result(&t->ssl);
    diagnostics->handshake_complete = t->ready;
    const char *version = mbedtls_ssl_get_version(&t->ssl);
    const char *cipher = mbedtls_ssl_get_ciphersuite(&t->ssl);
    if (version)
        snprintf(diagnostics->tls_version, sizeof(diagnostics->tls_version), "%s", version);
    if (cipher)
        snprintf(diagnostics->cipher_suite, sizeof(diagnostics->cipher_suite), "%s", cipher);
    const mbedtls_x509_crt *peer = mbedtls_ssl_get_peer_cert(&t->ssl);
    if (peer)
    {
        mbedtls_x509_dn_gets(diagnostics->peer_subject, sizeof(diagnostics->peer_subject),
                             &peer->subject);
        mbedtls_x509_dn_gets(diagnostics->peer_issuer, sizeof(diagnostics->peer_issuer),
                             &peer->issuer);
        format_date(diagnostics->peer_not_before, &peer->valid_from);
        format_date(diagnostics->peer_not_after, &peer->valid_to);
        if (mbedtls_sha256_ret(peer->raw.p, peer->raw.len, diagnostics->peer_sha256, 0))
            return RTAA_ESECURITY;
    }
    return RTAA_OK;
}
size_t rtaa_tls_pending(const rtaa_tls *t)
{
    return t ? t->input_size + mbedtls_ssl_get_bytes_avail(&t->ssl) : 0;
}
