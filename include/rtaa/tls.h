/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef RTAA_TLS_H
#define RTAA_TLS_H
#include "rtaa/core.h"
#ifdef __cplusplus
extern "C"
{
#endif
    typedef struct rtaa_tls rtaa_tls;
    typedef struct
    {
        void *ctx;
        void *(*allocate)(void *, size_t);
        void (*release)(void *, void *);
    } rtaa_allocator;
    typedef enum
    {
        RTAA_TLS_CA_HOSTNAME = 0,
        RTAA_TLS_ANDROID_AUTO_CA = 1,
        RTAA_TLS_CERT_PINNING = 2
    } rtaa_tls_trust_policy;
    typedef struct
    {
        int error_code;
        uint32_t verify_flags;
        bool handshake_complete;
        char tls_version[16];
        char cipher_suite[64];
        char peer_subject[256];
        char peer_issuer[256];
        char peer_not_before[24];
        char peer_not_after[24];
        uint8_t peer_sha256[32];
    } rtaa_tls_diagnostics;
    typedef struct
    {
        rtaa_allocator memory;
        const uint8_t *certificate, *private_key, *ca;
        size_t certificate_size, private_key_size, ca_size;
        rtaa_tls_trust_policy trust_policy;
        int (*random)(void *, uint8_t *, size_t);
        void *random_ctx;
        /* Pinning callback receives the SHA-256 hash of the peer leaf. Return
         * zero only for a provisioned, trusted pin. */
        int (*peer_fingerprint)(void *, const uint8_t sha256[32]);
        void *peer_ctx;
        const char *hostname;
    } rtaa_tls_config;
    /* No fallback credentials and no compiled-in private keys. PEM sizes include
     * the terminating NUL; DER sizes do not. mbedTLS 2.28 backend, TLS 1.2 only. */
    int rtaa_tls_create(const rtaa_tls_config *, rtaa_tls **);
    void rtaa_tls_destroy(rtaa_tls *);
    int rtaa_tls_ingest(rtaa_tls *, const uint8_t *, size_t);
    int rtaa_tls_output(rtaa_tls *, uint8_t *, size_t, size_t *);
    int rtaa_tls_handshake(rtaa_tls *);
    int rtaa_tls_encrypt(rtaa_tls *, const uint8_t *, size_t);
    int rtaa_tls_decrypt(rtaa_tls *, uint8_t *, size_t, size_t *);
    bool rtaa_tls_ready(const rtaa_tls *);
    size_t rtaa_tls_pending(const rtaa_tls *);
    int rtaa_tls_get_diagnostics(const rtaa_tls *, rtaa_tls_diagnostics *);
    size_t rtaa_tls_storage_size(void);
#ifdef __cplusplus
}
#endif
#endif
