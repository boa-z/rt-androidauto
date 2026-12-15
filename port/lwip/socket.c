#include "rtaa/lwip_socket.h"
#include <errno.h>
#include <limits.h>
#include <lwip/sockets.h>

static uint64_t now_ms(void *context)
{
    rtaa_lwip_socket *owner = context;
    return rtaa_rtthread_now_ms(&owner->clock);
}

static int transfer(rtaa_lwip_socket *owner, uint8_t *input, const uint8_t *output, size_t size,
                    uint32_t timeout)
{
    if (owner->fd < 0)
        return RTAA_EIO;
    if (!size)
        return 0;
    if (!input && !output)
        return RTAA_EINVAL;
    uint64_t start = now_ms(owner);
    uint64_t elapsed = 0;
    do
    {
        struct pollfd pending = { owner->fd, input ? POLLIN : POLLOUT, 0 };
        uint64_t left = timeout - elapsed;
        int ready = lwip_poll(&pending, 1, left > INT_MAX ? INT_MAX : (int)left);
        if (ready > 0)
        {
            size_t length = size > INT_MAX ? INT_MAX : size;
            int bytes = input ? lwip_recv(owner->fd, input, length, MSG_DONTWAIT)
                              : lwip_send(owner->fd, output, length, MSG_DONTWAIT);
            if (bytes > 0)
                return bytes;
            if (!bytes || (errno != EINTR && errno != EWOULDBLOCK && errno != EAGAIN))
                return RTAA_EIO;
        }
        else if (ready < 0 && errno != EINTR)
            return RTAA_EIO;
        elapsed = now_ms(owner) - start;
    } while (elapsed < timeout);
    return 0;
}

static int read_socket(void *context, uint8_t *data, size_t size, uint32_t timeout)
{
    return transfer(context, data, NULL, size, timeout);
}

static int write_socket(void *context, const uint8_t *data, size_t size, uint32_t timeout)
{
    return transfer(context, NULL, data, size, timeout);
}

static void cancel_socket(void *context)
{
    rtaa_lwip_socket *owner = context;
    if (owner->fd >= 0)
        lwip_shutdown(owner->fd, SHUT_RDWR);
}

static void close_socket(void *context)
{
    rtaa_lwip_socket *owner = context;
    if (owner->fd >= 0)
    {
        lwip_close(owner->fd);
        owner->fd = -1;
    }
}

int rtaa_lwip_socket_adopt(rtaa_lwip_socket *owner, int fd, rtaa_transport *transport)
{
    int type;
    socklen_t size = sizeof(type);
    struct sockaddr_storage peer;
    socklen_t peer_size = sizeof(peer);
    if (!owner || owner->fd != -1 || fd < 0 || !transport ||
        lwip_getsockopt(fd, SOL_SOCKET, SO_TYPE, &type, &size) || type != SOCK_STREAM ||
        lwip_getpeername(fd, (struct sockaddr *)&peer, &peer_size))
        return RTAA_EINVAL;
    *owner = (rtaa_lwip_socket){ fd, { 0, 0, false } };
    *transport =
        (rtaa_transport){ owner, read_socket, write_socket, now_ms, cancel_socket, close_socket };
    return RTAA_OK;
}
