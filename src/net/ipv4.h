#ifndef UCORE_NET_IPV4_H
#define UCORE_NET_IPV4_H

#include "arp.h"
#include "config.h"
#include "stats.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum {
    IPV4_HEADER_LEN = 20,
    IPV4_DEFAULT_TTL = 64,
    IPV4_MAX_PAYLOAD = NET_MTU - IPV4_HEADER_LEN,
    IPPROTO_ICMP = 1,
    IPPROTO_UDP = 17,
};

enum ipv4_tx_status {
    IPV4_TX_OK = 0,
    IPV4_TX_ARP_PENDING = 1,
    IPV4_TX_ERROR = -1,
};

struct ipv4_packet {
    uint32_t src_ip;
    uint32_t dst_ip;
    uint8_t protocol;
    uint8_t ttl;
    bool is_broadcast;
    const uint8_t *payload;
    size_t payload_len;
};

/* Validate and parse an IPv4 packet (drops bad header/checksum, fragments, and non-local dst). */
bool ipv4_parse(const struct net_config *cfg, const uint8_t *data, size_t length,
                struct ipv4_packet *out, struct net_stats *stats);

/* Build an IPv4 packet (IHL=5, TTL=64) in buf. Returns total byte length or 0 on overflow. */
size_t ipv4_build(uint8_t *buf, size_t capacity, uint32_t src_ip, uint32_t dst_ip,
                  uint8_t protocol, uint16_t id, const void *payload, size_t payload_len);

/* Send an IPv4 packet using ARP cache (or broadcast). Triggers ARP request on miss. */
enum ipv4_tx_status ipv4_send(const struct net_device *nic, const struct net_config *cfg,
                              struct arp_cache *cache, uint32_t dst_ip, uint8_t protocol,
                              const void *payload, size_t payload_len,
                              uint64_t now, struct net_stats *stats);

#endif
