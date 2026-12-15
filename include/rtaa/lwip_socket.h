/**
 * @file lwip_socket.h
 * @brief Native lwIP stream transport using the RT-Thread clock.
 * Read and write timeouts are in milliseconds; zero requests an immediate poll.
 * Transfers return bytes moved, zero for no progress, RTAA_EINVAL for a missing
 * nonempty buffer or RTAA_EIO for EOF, a closed descriptor or socket failure.
 */
#ifndef RTAA_LWIP_SOCKET_H
#define RTAA_LWIP_SOCKET_H
#include "rtaa/rtthread.h"
#ifdef __cplusplus
extern "C"
{
#endif
/** Caller-owned context for one serialized lwIP transport. */
typedef struct
{
    int fd;                    /**< Owned native lwIP descriptor, or -1 when unused. */
    rtaa_rtthread_clock clock; /**< Per-transport clock reset on adoption. */
} rtaa_lwip_socket;
/** Initializer for an unused lwIP socket context. */
#define RTAA_LWIP_SOCKET_INIT \
    {                         \
        -1,                   \
        {                     \
            0, 0, false       \
        }                     \
    }
/**
     * @brief Wrap a connected lwIP stream without duplicating its descriptor.
     * Serialize operations. Cancel shuts down both directions; close releases the
     * descriptor and permits reuse of the context.
     * @param[in,out] owner Caller storage initialized with RTAA_LWIP_SOCKET_INIT or
     * previously closed. Keep it at a stable address through transport close.
     * @param fd Native lwIP SOCK_STREAM descriptor, not an RT-Thread SAL descriptor.
     * Ownership transfers only on success.
     * @param[out] transport Callback table referencing owner, unchanged on failure.
     * @return RTAA_OK or RTAA_EINVAL for NULL arguments, an occupied context,
     * an invalid descriptor or a failed socket type or peer check.
     */
int rtaa_lwip_socket_adopt(rtaa_lwip_socket *owner, int fd, rtaa_transport *transport);
#ifdef __cplusplus
}
#endif
#endif
