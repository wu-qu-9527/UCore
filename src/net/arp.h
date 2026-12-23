#ifndef UCORE_NET_ARP_H
#define UCORE_NET_ARP_H

#include "../arch/riscv/timer.h"
#include "../net_dev.h"
#include "config.h"
#include "stats.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum {
    ARP_PACKET_LEN = 28,
    ARP_CACHE_SIZE = 16,
    ARP_OP_REQUEST = 1,
    ARP_OP_REPLY = 2,
};

#define ARP_TTL_TICKS (60ULL * QEMU_VIRT_TIMEBASE_HZ)

struct arp_entry {
    bool valid;
    uint32_t ip;
    uint8_t mac[NET_MAC_LEN];
    uint64_t updated_at;
};

struct arp_cache {
    struct arp_entry entries[ARP_CACHE_SIZE];
};

void arp_reset(struct arp_cache *cache);
uint32_t arp_next_hop(const struct net_config *cfg, uint32_t dst_ip);
bool arp_lookup(struct arp_cache *cache, uint32_t ip, uint64_t now,
                uint8_t mac_out[NET_MAC_LEN], struct net_stats *stats);
void arp_insert(struct arp_cache *cache, uint32_t ip, const uint8_t mac[NET_MAC_LEN], uint64_t now);
bool arp_send_request(const struct net_device *nic, const struct net_config *cfg,
                      uint32_t target_ip, struct net_stats *stats);
/* Returns true if a valid ARP packet was handled (and learns sender mapping). */
bool arp_handle(const struct net_device *nic, const struct net_config *cfg,
                struct arp_cache *cache, const uint8_t *payload, size_t length,
                uint64_t now, struct net_stats *stats);

#endif
