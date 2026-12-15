#define _POSIX_C_SOURCE 200809L
#include "rtaa/linux_socket.h"
#include <errno.h>
#include <limits.h>
#include <poll.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

static uint64_t now_ms(void *context)
{
    (void)context;
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (uint64_t)now.tv_sec * 1000 + (uint64_t)now.tv_nsec / 1000000;
}

static int failed(rtaa_linux_socket *socket, const char *operation, int error, short events)
{
    socket->failed_operation =
        __atomic_load_n(&socket->cancelled, __ATOMIC_ACQUIRE) ? "cancel" : operation;
    socket->error_number = error;
    socket->revents = events;
    return RTAA_EIO;
}

static int transfer(rtaa_linux_socket *socket, uint8_t *input, const uint8_t *output, size_t size,
                    uint32_t timeout)
{
    struct pollfd poll_fd = { socket->fd, input ? POLLIN : POLLOUT, 0 };
    if (socket->fd < 0)
        return failed(socket, "closed", EBADF, 0);
    if (!size)
        return 0;
    const uint64_t deadline = now_ms(NULL) + timeout;
    uint64_t remaining = timeout;
    do
    {
        int ready = poll(&poll_fd, 1, remaining > INT_MAX ? INT_MAX : (int)remaining);
        if (ready > 0)
        {
            size_t length = size > INT_MAX ? INT_MAX : size;
            ssize_t bytes = input ? recv(socket->fd, input, length, MSG_DONTWAIT)
                                  : send(socket->fd, output, length, MSG_DONTWAIT | MSG_NOSIGNAL);
            if (bytes > 0)
                return (int)bytes;
            if (!bytes)
                return failed(socket, input ? "recv-eof" : "send-zero", 0, poll_fd.revents);
            if (errno != EINTR && errno != EAGAIN && errno != EWOULDBLOCK)
                return failed(socket, input ? "recv" : "send", errno, poll_fd.revents);
        }
        else if (ready < 0 && errno != EINTR)
            return failed(socket, input ? "poll-in" : "poll-out", errno, 0);
        uint64_t now = now_ms(NULL);
        remaining = now < deadline ? deadline - now : 0;
    } while (remaining);
    return 0;
}

static int read_socket(void *context, uint8_t *data, size_t size, uint32_t timeout)
{
    return !data && size ? RTAA_EINVAL : transfer(context, data, NULL, size, timeout);
}

static int write_socket(void *context, const uint8_t *data, size_t size, uint32_t timeout)
{
    return !data && size ? RTAA_EINVAL : transfer(context, NULL, data, size, timeout);
}

static void cancel_socket(void *context)
{
    rtaa_linux_socket *socket = context;
    if (socket->fd >= 0)
    {
        __atomic_store_n(&socket->cancelled, true, __ATOMIC_RELEASE);
        shutdown(socket->fd, SHUT_RDWR);
    }
}

static void close_socket(void *context)
{
    rtaa_linux_socket *socket = context;
    if (socket->fd >= 0)
    {
        close(socket->fd);
        socket->fd = -1;
    }
}

int rtaa_linux_socket_adopt(rtaa_linux_socket *socket, int fd, rtaa_transport *transport)
{
    int type;
    socklen_t length = sizeof(type);
    struct sockaddr_storage peer;
    socklen_t peer_length = sizeof(peer);
    if (!socket || socket->fd != -1 || !transport || fd < 0 ||
        getsockopt(fd, SOL_SOCKET, SO_TYPE, &type, &length) || type != SOCK_STREAM ||
        getpeername(fd, (struct sockaddr *)&peer, &peer_length))
        return RTAA_EINVAL;
    *socket = (rtaa_linux_socket){ .fd = fd };
    *transport =
        (rtaa_transport){ socket, read_socket, write_socket, now_ms, cancel_socket, close_socket };
    return RTAA_OK;
}
