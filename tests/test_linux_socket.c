#include "rtaa/linux_socket.h"
#include <assert.h>
#include <fcntl.h>
#include <pthread.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

static void *read_until_cancel(void *context)
{
    rtaa_transport *transport = context;
    uint8_t byte;
    assert(transport->read(transport->ctx, &byte, 1, 30000) == RTAA_EIO);
    return NULL;
}

int main(void)
{
    rtaa_linux_socket owner = RTAA_LINUX_SOCKET_INIT;
    rtaa_transport transport;
    int pair[2];
    assert(socketpair(AF_UNIX, SOCK_DGRAM, 0, pair) == 0);
    assert(rtaa_linux_socket_adopt(&owner, pair[0], &transport) == RTAA_EINVAL);
    assert(fcntl(pair[0], F_GETFD) >= 0);
    close(pair[0]);
    close(pair[1]);
    assert(socketpair(AF_UNIX, SOCK_STREAM, 0, pair) == 0);
    assert(rtaa_linux_socket_adopt(&owner, pair[0], &transport) == RTAA_OK);
    assert(rtaa_linux_socket_adopt(&owner, pair[1], &transport) == RTAA_EINVAL);
    uint8_t byte = 0x5a;
    assert(transport.read(&owner, &byte, 1, 5) == 0);
    assert(rtaa_write_all(&transport, &byte, 1, 20) == RTAA_OK);
    byte = 0;
    assert(read(pair[1], &byte, 1) == 1 && byte == 0x5a);
    assert(write(pair[1], &byte, 1) == 1);
    assert(transport.read(&owner, &byte, 1, 0) == 1);
    pthread_t worker;
    assert(pthread_create(&worker, NULL, read_until_cancel, &transport) == 0);
    transport.cancel(&owner);
    assert(pthread_join(worker, NULL) == 0);
    assert(!strcmp(owner.failed_operation, "cancel"));
    assert(transport.write(&owner, &byte, 1, 0) == RTAA_EIO);
    transport.close(&owner);
    transport.close(&owner);
    assert(owner.fd == -1);
    close(pair[1]);
    assert(socketpair(AF_UNIX, SOCK_STREAM, 0, pair) == 0);
    assert(rtaa_linux_socket_adopt(&owner, pair[0], &transport) == RTAA_OK);
    assert(write(pair[1], &byte, 1) == 1);
    close(pair[1]);
    assert(!owner.failed_operation);
    assert(transport.read(&owner, &byte, 1, 0) == 1);
    assert(transport.read(&owner, &byte, 1, 0) == RTAA_EIO);
    assert(!strcmp(owner.failed_operation, "recv-eof") && !owner.error_number && owner.revents);
    assert(transport.write(&owner, &byte, 1, 0) == RTAA_EIO);
    assert(!strcmp(owner.failed_operation, "send") && owner.error_number);
    transport.close(&owner);
    return 0;
}
