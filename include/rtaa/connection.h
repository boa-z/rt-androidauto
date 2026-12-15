/* SPDX-License-Identifier: GPL-3.0-only */
/**
 * @file connection.h
 * @brief Poll-driven receiver sessions with bounded reconnect attempts.
 * Serialize all calls, including receiver access. Callbacks must not reenter the controller.
 */
#ifndef RTAA_CONNECTION_H
#define RTAA_CONNECTION_H
#include "rtaa/receiver.h"
#ifdef __cplusplus
extern "C"
{
#endif
/** Opaque controller owning at most one receiver at a time. */
typedef struct rtaa_connection rtaa_connection;
/** Current phase of the attempt cycle. */
typedef enum
{
    RTAA_CONNECTION_STOPPED,  /**< Not started, stopped or gracefully closed. */
    RTAA_CONNECTION_OPENING,  /**< Attempt deadline running. */
    RTAA_CONNECTION_SESSION,  /**< Receiver active, possibly still negotiating. */
    RTAA_CONNECTION_WAITING,  /**< Retry delay running. */
    RTAA_CONNECTION_EXHAUSTED /**< Terminal error or attempt limit reached. */
} rtaa_connection_state;
/** Platform callbacks for opening the same peer on every attempt. */
typedef struct
{
    void *ctx; /**< Borrowed platform context. */
    /**
         * @brief Advance one bounded step, enforcing peer and USB route identity.
         * @param ctx Platform context.
         * @param remaining_ms Remaining milliseconds, including enumeration or association.
         * @param[out] transport Fresh stream with mandatory cancel and close callbacks.
         * @return RTAA_AGAIN while pending, a negative error on failure, or RTAA_OK
         * to transfer ownership even if the deadline elapsed during this call.
         * Keep callbacks and context valid until close releases all resources synchronously.
         */
    int (*open)(void *ctx, uint32_t remaining_ms, rtaa_transport *transport);
    /**
         * @brief Cancel and synchronously release pending resources once per failed or
         * cancelled attempt, even before the first open step. Never called after transfer
         * for that attempt.
         * @param ctx Platform context.
         */
    void (*abandon)(void *ctx);
    /**
         * @brief Read the opening and retry clock.
         * @param ctx Platform context.
         * @return Monotonic time in milliseconds.
         */
    uint64_t (*now_ms)(void *ctx);
} rtaa_connector;
/**
     * @brief Session template and retry policy. Only RTAA_EIO and RTAA_ETIMEOUT
     * trigger retries. Delays double up to the cap; successful opens reset neither
     * the delay nor the attempt count.
     */
typedef struct
{
    rtaa_receiver_config receiver; /**< Transport ignored; memory_limit includes controller storage. */
    rtaa_connector connector;      /**< All three callbacks are required. */
    uint32_t open_timeout_ms;      /**< Positive deadline interval per attempt in milliseconds. */
    uint32_t retry_delay_ms;       /**< Positive initial retry delay in milliseconds. */
    uint32_t retry_delay_max_ms;   /**< Cap in milliseconds, at least retry_delay_ms. */
    uint32_t max_attempts;         /**< Positive limit per start, including the first attempt. */
} rtaa_connection_config;
/** Snapshot of the current or most recent cycle. */
typedef struct
{
    rtaa_connection_state state; /**< Current controller phase. */
    uint32_t attempts;           /**< Attempts begun, including any pending open. */
    int last_error;              /**< Last failure since start, or zero if none. */
} rtaa_connection_status;
/**
     * @brief Allocate a stopped controller using the receiver allocator.
     * @param config Shallow-copied settings. Keep referenced resources valid until destruction.
     * @param[out] out Caller-owned controller on success, NULL on failure.
     * @return RTAA_OK, RTAA_EINVAL for invalid arguments, callbacks or retry policy,
     * or RTAA_EBOUNDS for insufficient controller budget or allocation failure.
     * Receiver creation is deferred until a transport opens.
     */
int rtaa_connection_create(const rtaa_connection_config *config, rtaa_connection **out);
/**
     * @brief Stop and free the controller with its configured allocator.
     * @param connection Owned controller, or NULL for no action.
     */
void rtaa_connection_destroy(rtaa_connection *connection);
/**
     * @brief Reset cycle status and start the first deadline. Poll to open the transport.
     * @param connection Stopped or exhausted controller.
     * @return RTAA_OK or RTAA_ESTATE for NULL or an active cycle.
     */
int rtaa_connection_start(rtaa_connection *connection);
/**
     * @brief Advance backoff, opening or receiver processing by one step.
     * @param connection Active controller.
     * @return RTAA_OK for normal progress or graceful closure, RTAA_AGAIN for
     * pending work or retry, RTAA_EINVAL for NULL, RTAA_ESTATE for an inactive
     * cycle, or a terminal opening or receiver error. Check status for the phase.
     */
int rtaa_connection_poll(rtaa_connection *connection);
/**
     * @brief Feed received bytes through the controller's session and retry policy.
     * @param connection Controller in RTAA_CONNECTION_SESSION.
     * @param data Input borrowed only for this call.
     * @param size Number of input bytes.
     * @return RTAA_OK on success or graceful closure, RTAA_AGAIN for a scheduled
     * retry, RTAA_ESTATE without a session, or a terminal receiver error.
     */
int rtaa_connection_feed(rtaa_connection *connection, const uint8_t *data, size_t size);
/**
     * @brief Stop immediately and synchronously release the session or pending open.
     * For graceful closure call rtaa_receiver_shutdown() and continue polling first.
     * @param connection Controller to stop; NULL and repeated stops are harmless.
     */
void rtaa_connection_stop(rtaa_connection *connection);
/**
     * @brief Copy status without advancing the cycle. NULL arguments cause no action.
     * @param connection Controller to inspect.
     * @param[out] out Caller-provided snapshot storage.
     */
void rtaa_connection_get_status(const rtaa_connection *connection, rtaa_connection_status *out);
/**
     * @brief Borrow the receiver for serialized input, statistics or graceful shutdown.
     * Never destroy, poll or feed it directly. The next controller poll handles failures.
     * @param connection Controller to inspect.
     * @return Receiver valid only until the next controller call, or NULL for a
     * NULL controller or absent session.
     */
rtaa_receiver *rtaa_connection_receiver(rtaa_connection *connection);
#ifdef __cplusplus
}
#endif
#endif
