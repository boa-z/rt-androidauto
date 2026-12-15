/* SPDX-License-Identifier: GPL-3.0-only */
/** @file tls.h
 * @brief Nonblocking TLS 1.2 client backed by mbedTLS 2.28.x.
 *
 * Serialize operations on each session. Callbacks must not reenter it.
 * The caller retains ownership of all I/O buffers. No fallback credentials
 * or compiled-in private keys are provided.
 */
#ifndef RTAA_TLS_H
#define RTAA_TLS_H
#include "rtaa/core.h"
#ifdef __cplusplus
extern "C"
{
#endif
/** @brief Opaque client session owned by the caller until rtaa_tls_destroy(). */
typedef struct rtaa_tls rtaa_tls;
/** @brief Paired storage callbacks for library objects. */
typedef struct
{
    void *ctx; /**< Borrowed context valid through the last release. */
    /** @brief Provide suitably aligned object storage.
         * @param ctx Allocator context.
         * @param size Required bytes.
         * @return Storage for library use until release, or NULL on failure.
         */
    void *(*allocate)(void *ctx, size_t size);
    /** @brief Reclaim storage previously returned by allocate.
         * @param ctx Allocator context.
         * @param data Allocation no longer used by the library.
         */
    void (*release)(void *ctx, void *data);
} rtaa_allocator;
/** @brief Server authentication policy. Only RTAA_TLS_CA_HOSTNAME uses the hostname. */
typedef enum
{
    RTAA_TLS_CA_HOSTNAME = 0,     /**< Verify the CA chain and hostname. See rtaa_tls_config for legacy pins. */
    RTAA_TLS_ANDROID_AUTO_CA = 1, /**< Check the Google Automotive Link root, chain and leaf organization fields. */
    RTAA_TLS_CERT_PINNING = 2     /**< Require both CA verification and a trusted leaf fingerprint. */
} rtaa_tls_trust_policy;
/** @brief Self-contained handshake snapshot. Peer fields remain zeroed if no
     * certificate is available. Validity timestamps use UTC (YYYY-MM-DDThh:mm:ssZ).
     */
typedef struct
{
    int error_code;          /**< Last recorded mbedTLS handshake error, or zero. */
    uint32_t verify_flags;   /**< X.509 verification flags, or UINT32_MAX if unavailable. */
    bool handshake_complete; /**< Handshake succeeded, even if later I/O failed. */
    char tls_version[16];
    char cipher_suite[64];
    char peer_subject[256];
    char peer_issuer[256];
    char peer_not_before[24];
    char peer_not_after[24];
    uint8_t peer_sha256[32]; /**< SHA-256 digest of the DER leaf certificate. */
} rtaa_tls_diagnostics;
/** @brief Check for certificate expiration reported by verification.
     * @param info Borrowed diagnostics snapshot.
     * @return True if the expired flag is set; false for NULL or unavailable flags.
     */
bool rtaa_tls_expired(const rtaa_tls_diagnostics *info);
/** @brief Check for a certificate whose validity period has not started.
     * @param info Borrowed diagnostics snapshot.
     * @return True if the future flag is set; false for NULL or unavailable flags.
     */
bool rtaa_tls_not_yet_valid(const rtaa_tls_diagnostics *info);
/** @brief Securely zero caller storage without freeing it.
     * @param[out] data Writable buffer; NULL is ignored.
     * @param size Bytes to erase; zero does nothing.
     */
void rtaa_secure_clear(void *data, size_t size);
/** @brief Client credentials, trust settings and callbacks.
     *
     * Credential lengths count bytes including the terminating NUL for PEM,
     * but only the encoded bytes for DER. Supply a matching unencrypted private
     * key. Credential buffers and hostname are borrowed during creation only.
     * Keep callbacks and their contexts valid through destruction.
     *
     * RTAA_TLS_CA_HOSTNAME normally requires a CA, a nonempty hostname and no
     * fingerprint callback. For legacy configurations only, supplying the callback
     * with NULL CA, zero CA size and NULL hostname selects leaf pin verification
     * instead. RTAA_TLS_ANDROID_AUTO_CA requires a CA and forbids the callback.
     * RTAA_TLS_CERT_PINNING requires both a CA and the callback.
     */
typedef struct
{
    rtaa_allocator memory; /**< Required allocator for the session object. */
    const uint8_t *certificate, *private_key, *ca;
    size_t certificate_size, private_key_size, ca_size;
    rtaa_tls_trust_policy trust_policy;
    /** @brief Supply cryptographically secure random bytes.
         * @param ctx Borrowed random_ctx.
         * @param[out] data Destination valid only during the callback.
         * @param size Exact byte count requested.
         * @return Zero after filling the entire buffer, nonzero on failure.
         */
    int (*random)(void *ctx, uint8_t *data, size_t size);
    void *random_ctx; /**< Caller context for random. */
    /** @brief Check the peer leaf certificate against provisioned pins.
         * @param ctx Borrowed peer_ctx.
         * @param sha256 Borrowed 32-byte DER certificate digest valid only during the call.
         * @return Zero only for a trusted pin, nonzero to reject.
         */
    int (*peer_fingerprint)(void *ctx, const uint8_t sha256[32]);
    void *peer_ctx;       /**< Caller context for peer_fingerprint. */
    const char *hostname; /**< NUL-terminated expected server name for hostname verification. */
} rtaa_tls_config;
/** @brief Allocate and configure a client before starting the handshake.
     * @param config Borrowed settings copied by value; see rtaa_tls_config for lifetimes.
     * @param[out] out Receives a session to release with rtaa_tls_destroy(), or NULL on failure.
     * @return RTAA_OK, RTAA_EINVAL for invalid arguments or policy settings,
     * RTAA_EBOUNDS if session allocation fails, or RTAA_ESECURITY for credential
     * or TLS setup failure.
     */
int rtaa_tls_create(const rtaa_tls_config *config, rtaa_tls **out);
/** @brief Free backend resources, wipe the session and release its storage.
     * @param tls Owned session consumed by this call; NULL is ignored.
     */
void rtaa_tls_destroy(rtaa_tls *tls);
/** @brief Copy incoming TLS bytes into the session's input queue.
     * @param[in,out] tls Borrowed session.
     * @param data Borrowed wire data; may be NULL for zero size.
     * @param size Bytes to enqueue.
     * @return RTAA_OK, RTAA_EINVAL for invalid pointers, RTAA_ESTATE for a
     * failed session, or RTAA_EBOUNDS if queue overflow permanently fails it.
     */
int rtaa_tls_ingest(rtaa_tls *tls, const uint8_t *data, size_t size);
/** @brief Drain all queued outbound TLS bytes, including handshake traffic.
     * @param[in,out] tls Borrowed session.
     * @param[out] data Caller destination.
     * @param capacity Available bytes.
     * @param[out] size Bytes copied on success, possibly zero.
     * @return RTAA_OK, RTAA_EINVAL for NULL arguments, or RTAA_EBOUNDS if
     * the buffer is too small. Errors leave the queue intact.
     */
int rtaa_tls_output(rtaa_tls *tls, uint8_t *data, size_t capacity, size_t *size);
/** @brief Advance the handshake without blocking. Drain rtaa_tls_output()
     * even on completion and supply peer bytes with rtaa_tls_ingest().
     * @param[in,out] tls Borrowed session.
     * @return RTAA_OK on completion, RTAA_AGAIN to retry after I/O, RTAA_ESTATE
     * for NULL or failed sessions, or RTAA_ESECURITY for fatal handshake or trust failure.
     */
int rtaa_tls_handshake(rtaa_tls *tls);
/** @brief Encrypt plaintext and queue the resulting bytes for rtaa_tls_output().
     * @param[in,out] tls Borrowed session with a completed handshake.
     * @param data Borrowed plaintext.
     * @param size Byte count from 1 through RTAA_PLAIN_MAX.
     * @return RTAA_OK, RTAA_EINVAL for invalid pointers or size, RTAA_ESTATE
     * if not ready, or RTAA_ESECURITY if an incomplete or failed write permanently fails the session.
     */
int rtaa_tls_encrypt(rtaa_tls *tls, const uint8_t *data, size_t size);
/** @brief Read available plaintext without blocking.
     * @param[in,out] tls Borrowed session with a completed handshake.
     * @param[out] data Caller destination.
     * @param capacity Available bytes, from 1 through INT_MAX.
     * @param[out] size Bytes read, zero on failure after argument validation.
     * @return RTAA_OK for plaintext, RTAA_AGAIN to retry after I/O, RTAA_EINVAL
     * for invalid arguments, RTAA_ESTATE if not ready, or RTAA_ESECURITY for
     * peer closure or fatal read failure. The latter permanently fails the session.
     */
int rtaa_tls_decrypt(rtaa_tls *tls, uint8_t *data, size_t capacity, size_t *size);
/** @brief Check whether application data can be exchanged.
     * @param tls Borrowed session.
     * @return True only for a non-NULL session that completed the handshake and has not failed.
     */
bool rtaa_tls_ready(const rtaa_tls *tls);
/** @brief Count buffered input, not necessarily immediately readable plaintext.
     * @param tls Borrowed session.
     * @return Queued wire bytes plus available decrypted bytes, or zero for NULL.
     */
size_t rtaa_tls_pending(const rtaa_tls *tls);
/** @brief Copy handshake and peer diagnostics, including after failure.
     * @param tls Borrowed session.
     * @param[out] diagnostics Caller-owned snapshot valid independently of the session.
     * @return RTAA_OK, RTAA_EINVAL for NULL arguments, or RTAA_ESECURITY if hashing the peer certificate fails.
     */
int rtaa_tls_get_diagnostics(const rtaa_tls *tls, rtaa_tls_diagnostics *diagnostics);
/** @brief Query the session allocation size without allocating storage.
     * @return Bytes requested from the configured allocator, excluding separate backend allocations.
     */
size_t rtaa_tls_storage_size(void);
#ifdef __cplusplus
}
#endif
#endif
