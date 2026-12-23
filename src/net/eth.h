#ifndef UCORE_NET_ETH_H
#define UCORE_NET_ETH_H

#include "../net_dev.h"
#include "stats.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum {
    ETH_TYPE_IPV4 = 0x0800,
    ETH_TYPE_ARP = 0x0806,
};

struct eth_frame {
    uint8_t dst[NET_MAC_LEN];
    uint8_t src[NET_MAC_LEN];
    uint16_t ethertype;
    const uint8_t *payload;
    size_t payload_len;
};

bool eth_is_broadcast(const uint8_t mac[NET_MAC_LEN]);
bool eth_mac_equal(const uint8_t a[NET_MAC_LEN], const uint8_t b[NET_MAC_LEN]);

/* Validate Ethernet II length and destination MAC (local unicast or broadcast). */
bool eth_parse(const uint8_t *frame, size_t length, const uint8_t local_mac[NET_MAC_LEN],
               struct eth_frame *out, struct net_stats *stats);

/* Build and transmit an Ethernet II frame via nic->send. */
bool eth_send(const struct net_device *nic, const uint8_t dst_mac[NET_MAC_LEN],
              uint16_t ethertype, const void *payload, size_t payload_len,
              struct net_stats *stats);

#endif
