#include "rtaa/lwip_socket.h"
#include <assert.h>
#include <lwip/netif.h>
#include <lwip/sockets.h>
#include <lwip/tcpip.h>
#include <semaphore.h>

static struct netif loopback;
static sem_t initialized;

uint32_t rt_tick_get(void)
{
    return sys_now();
}

static err_t init_loopback(struct netif *interface)
{
    interface->name[0] = 'l';
    interface->name[1] = 'o';
    interface->mtu = 1500;
    return ERR_OK;
}

static void stack_ready(void *unused)
{
    (void)unused;
    ip4_addr_t address, mask, gateway;
    IP4_ADDR(&address, 192, 0, 2, 1);
    IP4_ADDR(&mask, 255, 255, 255, 0);
    ip4_addr_set_zero(&gateway);
    assert(netif_add(&loopback, &address, &mask, &gateway, NULL, init_loopback, tcpip_input));
    netif_set_up(&loopback);
    netif_set_link_up(&loopback);
    sem_post(&initialized);
}

int main(void)
{
    assert(!sem_init(&initialized, 0, 0));
    tcpip_init(stack_ready, NULL);
    assert(!sem_wait(&initialized));
    sem_destroy(&initialized);
    int listener = lwip_socket(AF_INET, SOCK_STREAM, 0);
    int client = lwip_socket(AF_INET, SOCK_STREAM, 0);
    assert(listener >= 0 && client >= 0);
    rtaa_lwip_socket owner = RTAA_LWIP_SOCKET_INIT;
    rtaa_transport io;
    assert(rtaa_lwip_socket_adopt(&owner, client, &io) == RTAA_EINVAL);
    struct sockaddr_in address = { .sin_family = AF_INET,
                                   .sin_addr = { .s_addr = PP_HTONL(0xc0000201) } };
    socklen_t size = sizeof(address);
    assert(!lwip_bind(listener, (struct sockaddr *)&address, size));
    assert(!lwip_getsockname(listener, (struct sockaddr *)&address, &size));
    assert(!lwip_listen(listener, 1));
    assert(!lwip_connect(client, (struct sockaddr *)&address, size));
    int peer = lwip_accept(listener, NULL, NULL);
    assert(peer >= 0 && rtaa_lwip_socket_adopt(&owner, client, &io) == RTAA_OK);
    assert(rtaa_lwip_socket_adopt(&owner, peer, &io) == RTAA_EINVAL);
    uint8_t byte = 42;
    assert(io.read(io.ctx, &byte, 1, 5) == 0);
    assert(io.write(io.ctx, &byte, 1, 100) == 1);
    byte = 0;
    assert(lwip_recv(peer, &byte, 1, 0) == 1 && byte == 42);
    assert(lwip_send(peer, &byte, 1, 0) == 1);
    assert(!lwip_close(peer));
    assert(io.read(io.ctx, &byte, 1, 100) == 1 && byte == 42);
    assert(io.read(io.ctx, &byte, 1, 100) == RTAA_EIO);
    io.cancel(io.ctx);
    io.close(io.ctx);
    io.close(io.ctx);
    assert(owner.fd == -1);
    assert(!lwip_close(listener));
    return 0;
}
