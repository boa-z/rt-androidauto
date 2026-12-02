#ifndef RTAA_LWIP_SOCKET_H
#define RTAA_LWIP_SOCKET_H
#include "rtaa/rtthread.h"
#ifdef __cplusplus
extern "C"
{
#endif
    typedef struct
    {
        int fd;
        rtaa_rtthread_clock clock;
    } rtaa_lwip_socket;
#define RTAA_LWIP_SOCKET_INIT                                                                      \
    {                                                                                              \
        -1,                                                                                        \
        {                                                                                          \
            0, 0, false                                                                            \
        }                                                                                          \
    }
    /* Takes ownership of a connected lwIP stream descriptor on success. Use
     * lwIP's descriptor namespace directly, including when RT-Thread uses SAL.
     * Serialize operations, and close before reusing the owner. */
    int rtaa_lwip_socket_adopt(rtaa_lwip_socket *, int fd, rtaa_transport *);
#ifdef __cplusplus
}
#endif
#endif
