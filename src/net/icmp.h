#ifndef UCORE_NET_ICMP_H
#define UCORE_NET_ICMP_H

#include "ipv4.h"
#include "stats.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum {
    ICMP_HEADER_LEN = 8,
    ICMP_TYPE_ECHO_REPLY = 0,
    ICMP_TYPE_ECHO_REQUEST = 8,
    ICMP_MAX_PACKET = IPV4_MAX_PAYLOAD,
    ICMP_SOCKET_LIMIT = 4,
    ICMP_RX_QUEUE = 4,
};

struct icmp_rx_packet {
    uint32_t src_ip;
    uint16_t length;
    uint8_t data[ICMP_MAX_PACKET];
};

struct icmp_socket {
    bool in_use;
    uint16_t id;
    size_t head;
    size_t tail;
    size_t count;
    struct icmp_rx_packet queue[ICMP_RX_QUEUE];
};

struct icmp_state {
    uint16_t next_id;
    struct icmp_socket sockets[ICMP_SOCKET_LIMIT];
};

void icmp_reset(struct icmp_state *state);
int icmp_socket_open(struct icmp_state *state);
void icmp_socket_close(struct icmp_state *state, int handle);
bool icmp_socket_has_data(const struct icmp_state *state, int handle);
long icmp_socket_recv(struct icmp_state *state, int handle,
                      void *out, size_t capacity, uint32_t *src_ip);

/* Build an ICMP Echo Request for socket handle in buf. Returns byte length or 0 on error. */
size_t icmp_build_echo(const struct icmp_state *state, int handle,
                       const void *payload, size_t length, uint8_t *buf, size_t capacity);

/* Handle incoming ICMP packet. Returns true if an Echo Reply needs to be sent to reply_ip. */
bool icmp_handle(struct icmp_state *state, const struct ipv4_packet *ip,
                 uint8_t *reply_buf, size_t reply_cap, size_t *reply_len,
                 uint32_t *reply_ip, struct net_stats *stats);

#endif
