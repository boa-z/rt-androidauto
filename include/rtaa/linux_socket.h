/**
 * @file linux_socket.h
 * @brief Linux stream transport using poll and CLOCK_MONOTONIC.
 * Read and write timeouts are in milliseconds; zero requests an immediate poll.
 * Transfers return bytes moved, zero for no progress, RTAA_EINVAL for a missing
 * nonempty buffer or RTAA_EIO for EOF, a closed descriptor or socket failure.
 */
#ifndef RTAA_LINUX_SOCKET_H
#define RTAA_LINUX_SOCKET_H
#include "rtaa/core.h"
#ifdef __cplusplus
extern "C"
{
#endif
/** Caller-owned transport context with diagnostics retained after close. */
typedef struct
{
    int fd;                       /**< Owned descriptor, or -1 when unused. */
    const char *failed_operation; /**< Static failure label, or NULL before failure. */
    int error_number;             /**< Recorded errno, or zero when unavailable. */
    short revents;                /**< Poll event mask at failure, or zero when unavailable. */
    bool cancelled;               /**< Set when cancellation requests socket shutdown. */
} rtaa_linux_socket;
/** Initializer for an unused Linux socket context. */
#define RTAA_LINUX_SOCKET_INIT { -1, NULL, 0, 0, false }
/**
     * @brief Wrap a connected Linux stream without duplicating its descriptor.
     * Serialize operations. Cancel shuts down both directions; close releases the
     * descriptor and permits reuse of the context.
     * @param[in,out] socket Caller storage initialized with RTAA_LINUX_SOCKET_INIT or
     * previously closed. Keep it at a stable address through transport close.
     * @param fd Connected SOCK_STREAM descriptor, transferred only on success.
     * @param[out] transport Callback table referencing socket, unchanged on failure.
     * @return RTAA_OK or RTAA_EINVAL for NULL arguments, an occupied context,
     * an invalid descriptor or a failed socket type or peer check.
     */
int rtaa_linux_socket_adopt(rtaa_linux_socket *socket, int fd, rtaa_transport *transport);
#ifdef __cplusplus
}
#endif
#endif
