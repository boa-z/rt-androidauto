/* SPDX-License-Identifier: GPL-3.0-only */
/**
 * @file wireless.h
 * @brief Heap-free wireless bootstrap over authenticated, encrypted RFCOMM.
 * Advertise the service via SDP and start the WPA2 AP and TCP listener before
 * either begin call. Serialize operations; callbacks must not reenter the object.
 * Only a separately authenticated AAP/TLS session establishes projection.
 */
#ifndef RTAA_WIRELESS_H
#define RTAA_WIRELESS_H
#include "rtaa/core.h"
#ifdef __cplusplus
extern "C"
{
#endif
/** Bluetooth service UUID for SDP registration. */
#define RTAA_WIRELESS_UUID "4de17a00-52cb-11e6-bdf4-0800200c9a66"
/** Maximum payload in bytes, excluding the four-byte frame header. */
#define RTAA_WIRELESS_PAYLOAD_MAX 1024u
/** Bootstrap phase, independent of TCP session authentication. */
typedef enum
{
    RTAA_WIRELESS_IDLE,        /**< Zero-initialized storage. */
    RTAA_WIRELESS_WAIT_INFO,   /**< Advertising the endpoint or exchanging credentials. */
    RTAA_WIRELESS_WAIT_TCP,    /**< Credentials sent; TCP acceptance is external. */
    RTAA_WIRELESS_FAILED,      /**< Terminal error retained until close. */
    RTAA_WIRELESS_CLOSED,      /**< Stream released and secrets cleared. */
    RTAA_WIRELESS_WAIT_VERSION /**< Negotiating WPP 6.0. */
} rtaa_wireless_state;
/** AP and listener settings. Begin copies all NUL-terminated strings. */
typedef struct
{
    const char *ssid;    /**< Network name, 1 to 32 bytes. */
    const char *key;     /**< WPA2 passphrase of 8 to 63 printable ASCII bytes or 64 hex digits. */
    const char *bssid;   /**< Nonzero unicast MAC as six colon-separated hex pairs. */
    const char *address; /**< Dotted IPv4; first octet 1..223 except 127, last not 255. */
    uint16_t port;       /**< Nonzero TCP listener port. */
    bool dynamic_ap;     /**< Advertise a dynamic rather than static AP. */
    uint32_t timeout_ms; /**< Positive total bootstrap budget in milliseconds from begin. */
} rtaa_wireless_config;
/**
     * @brief Report raw peer fields synchronously during poll, not projection success.
     * @param ctx User context supplied at begin.
     * @param message Version response (5), connect status (6), start response (7) or rejection (10).
     * @param has_status Whether the numeric field was present.
     * @param status Raw status, state or reason; ignore when has_status is false.
     * @param status_text Optional connect text, borrowed until return, or NULL.
     */
typedef void (*rtaa_wireless_status_fn)(void *ctx, uint16_t message, bool has_status,
                                        int32_t status, const char *status_text);
/** Caller-owned bootstrap storage. Do not copy or modify while active. */
typedef struct
{
    rtaa_transport io;              /**< Owned stream after successful begin. */
    rtaa_wireless_state state;      /**< Current bootstrap phase. */
    rtaa_wireless_status_fn status; /**< Optional peer notification callback. */
    void *status_ctx;               /**< Borrowed callback context. */
    /** Receive and transmit frames including headers. */
    uint8_t rx[RTAA_WIRELESS_PAYLOAD_MAX + 4], tx[RTAA_WIRELESS_PAYLOAD_MAX + 4];
    /** Buffered receive bytes, queued frame bytes and bytes already written. */
    size_t rx_used, tx_size, tx_sent;
    uint64_t started;    /**< Transport clock at begin in milliseconds. */
    uint32_t timeout_ms; /**< Total deadline interval in milliseconds. */
    /** Private copies of the AP credentials and identity. */
    char ssid[33], key[65], bssid[18];
    bool dynamic_ap;  /**< Advertised AP type flag. */
    uint16_t sending; /**< Most recently queued message ID. */
    int error;        /**< Negative result in RTAA_WIRELESS_FAILED. */
    char address[16]; /**< Copied listener IPv4 address. */
    uint16_t port;    /**< Advertised TCP port. */
} rtaa_wireless;
/**
     * @brief Queue start (1) directly. Poll to answer info requests (2) with credentials (3).
     * @param[out] wireless Fresh or closed storage. Close after successful begin, even if poll fails.
     * @param io RFCOMM transport with all callbacks. The table is copied; only success
     * transfers the stream. Keep callbacks and their context valid through close.
     * @param config AP and listener settings copied during the call.
     * @param status Optional status callback, or NULL.
     * @param ctx Borrowed callback context valid through close.
     * @return RTAA_OK, RTAA_EINVAL for invalid inputs or RTAA_EBOUNDS on encoding failure.
     */
int rtaa_wireless_begin(rtaa_wireless *wireless, const rtaa_transport *io, const rtaa_wireless_config *config,
                        rtaa_wireless_status_fn status, void *ctx);
/**
     * @brief Queue a WPP 6.0 probe (4). Only a matching response (5) with status
     * zero enables endpoint advertisement. Setup-info (11) is unsupported.
     * @param[out] wireless Fresh or closed storage; close after successful begin.
     * @param io RFCOMM transport with the same ownership rules as rtaa_wireless_begin().
     * @param config Copied settings; the total timeout includes version negotiation.
     * @param frequency_mhz Nonzero active AP frequency in MHz.
     * @param status Optional status callback, or NULL.
     * @param ctx Borrowed callback context valid through close.
     * @return RTAA_OK, RTAA_EINVAL for invalid inputs or RTAA_EBOUNDS on encoding failure.
     */
int rtaa_wireless_begin_versioned(rtaa_wireless *wireless, const rtaa_transport *io,
                                  const rtaa_wireless_config *config, uint16_t frequency_mhz,
                                  rtaa_wireless_status_fn status, void *ctx);
/**
     * @brief Perform at most one read or write, including ping handling (8/9).
     * @param wireless Active bootstrap. Polling does not accept TCP or close the stream.
     * @param io_timeout_ms Positive I/O budget in milliseconds, capped by the remaining deadline.
     * @return RTAA_AGAIN on progress or no progress, including RTAA_WIRELESS_WAIT_TCP;
     * RTAA_EINVAL for NULL or zero timeout, RTAA_ESTATE for idle or closed storage.
     * Terminal errors persist: RTAA_ETIMEOUT on expiry, RTAA_ESECURITY on rejection,
     * RTAA_EPROTO for malformed or out-of-order data, RTAA_ENOTSUP for unsupported
     * messages or versions, RTAA_EBOUNDS for frame limits, RTAA_EIO for excessive
     * transfer counts, or a negative transport error.
     */
int rtaa_wireless_poll(rtaa_wireless *wireless, uint32_t io_timeout_ms);
/**
     * @brief Cancel and close the stream once and erase stored credentials and buffers.
     * @param wireless Successfully started object. NULL, idle and closed objects are ignored.
     */
void rtaa_wireless_close(rtaa_wireless *wireless);
#ifdef __cplusplus
}
#endif
#endif
