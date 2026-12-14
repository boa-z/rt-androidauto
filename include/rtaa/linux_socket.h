#ifndef RTAA_LINUX_SOCKET_H
#define RTAA_LINUX_SOCKET_H
#include "rtaa/core.h"
#ifdef __cplusplus
extern "C"
{
#endif
    typedef struct
    {
        int fd;
        const char *failed_operation;
        int error_number;
        short revents;
        bool cancelled;
    } rtaa_linux_socket;
#define RTAA_LINUX_SOCKET_INIT {-1, NULL, 0, 0, false}
    int rtaa_linux_socket_adopt(rtaa_linux_socket *, int fd, rtaa_transport *);
#ifdef __cplusplus
}
#endif
#endif
