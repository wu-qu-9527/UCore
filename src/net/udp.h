#ifndef UCORE_NET_UDP_H
#define UCORE_NET_UDP_H

#include "ipv4.h"
#include "stats.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum {
    UDP_HEADER_LEN = 8,
    UDP_MAX_PAYLOAD = IPV4_MAX_PAYLOAD - UDP_HEADER_LEN,
    UDP_SOCKET_LIMIT = 8,
    UDP_RX_QUEUE = 4,
    UDP_EPHEMERAL_START = 49152,
    UDP_EPHEMERAL_END = 65535,
};

struct udp_rx_datagram {
    uint32_t src_ip;
    uint16_t src_port;
    uint16_t length;
    uint8_t data[UDP_MAX_PAYLOAD];
};

struct udp_socket {
    bool in_use;
    bool bound;
    uint32_t local_ip;
    uint16_t local_port;
    size_t head;
    size_t tail;
    size_t count;
    struct udp_rx_datagram queue[UDP_RX_QUEUE];
};

struct udp_state {
    uint16_t next_ephemeral;
    struct udp_socket sockets[UDP_SOCKET_LIMIT];
};

void udp_reset(struct udp_state *state);
int udp_socket_open(struct udp_state *state);
void udp_socket_close(struct udp_state *state, int handle);
/* Returns 0 on success, -1 if invalid handle, -2 if port already in use. */
int udp_socket_bind(struct udp_state *state, int handle, uint32_t ip, uint16_t port);
bool udp_socket_has_data(const struct udp_state *state, int handle);
long udp_socket_recv(struct udp_state *state, int handle, void *out, size_t capacity,
                     uint32_t *src_ip, uint16_t *src_port);
/* Builds a UDP packet into buf (auto-assigns ephemeral port if unbound). Returns packet length or 0. */
size_t udp_build(struct udp_state *state, int handle, uint32_t src_ip, uint32_t dst_ip,
                 uint16_t dst_port, const void *payload, size_t length,
                 uint8_t *buf, size_t capacity);
void udp_handle(struct udp_state *state, const struct ipv4_packet *ip, struct net_stats *stats);

#endif
