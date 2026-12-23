#include "arp.h"
#include "../memory.h"
#include "byteorder.h"
#include "eth.h"

enum {
    ARP_HTYPE_ETH = 1,
    ARP_PTYPE_IPV4 = 0x0800,
    ARP_HLEN_ETH = 6,
    ARP_PLEN_IPV4 = 4,
};

static bool mac_is_zero(const uint8_t mac[NET_MAC_LEN])
{
    for (size_t i = 0; i < NET_MAC_LEN; ++i) {
        if (mac[i] != 0) {
            return false;
        }
    }
    return true;
}

static bool valid_sender(uint32_t ip, const uint8_t mac[NET_MAC_LEN])
{
    return ip != 0 && ip != 0xffffffffu && !mac_is_zero(mac) && !eth_is_broadcast(mac);
}

void arp_reset(struct arp_cache *cache)
{
    memset(cache, 0, sizeof(*cache));
}

uint32_t arp_next_hop(const struct net_config *cfg, uint32_t dst_ip)
{
    if ((dst_ip & cfg->netmask) == (cfg->ip & cfg->netmask)) {
        return dst_ip;
    }
    return cfg->gateway;
}

bool arp_lookup(struct arp_cache *cache, uint32_t ip, uint64_t now,
                uint8_t mac_out[NET_MAC_LEN], struct net_stats *stats)
{
    for (size_t i = 0; i < ARP_CACHE_SIZE; ++i) {
        struct arp_entry *entry = &cache->entries[i];
        if (!entry->valid || entry->ip != ip) {
            continue;
        }
        if (now - entry->updated_at >= ARP_TTL_TICKS) {
            entry->valid = false;
            break;
        }
        if (mac_out != NULL) {
            memcpy(mac_out, entry->mac, NET_MAC_LEN);
        }
        if (stats) {
            ++stats->arp_hits;
        }
        return true;
    }
    if (stats) {
        ++stats->arp_misses;
    }
    return false;
}

void arp_insert(struct arp_cache *cache, uint32_t ip, const uint8_t mac[NET_MAC_LEN], uint64_t now)
{
    if (!valid_sender(ip, mac)) {
        return;
    }

    size_t victim = 0;
    uint64_t oldest = UINT64_MAX;
    for (size_t i = 0; i < ARP_CACHE_SIZE; ++i) {
        struct arp_entry *entry = &cache->entries[i];
        if (entry->valid && entry->ip == ip) {
            memcpy(entry->mac, mac, NET_MAC_LEN);
            entry->updated_at = now;
            return;
        }
        if (!entry->valid) {
            victim = i;
            oldest = 0;
            break;
        }
        if (entry->updated_at < oldest) {
            oldest = entry->updated_at;
            victim = i;
        }
    }

    struct arp_entry *slot = &cache->entries[victim];
    slot->valid = true;
    slot->ip = ip;
    memcpy(slot->mac, mac, NET_MAC_LEN);
    slot->updated_at = now;
}

static void encode_arp(uint8_t out[ARP_PACKET_LEN], uint16_t oper,
                       const uint8_t sha[NET_MAC_LEN], uint32_t spa,
                       const uint8_t tha[NET_MAC_LEN], uint32_t tpa)
{
    put_be16(out + 0, ARP_HTYPE_ETH);
    put_be16(out + 2, ARP_PTYPE_IPV4);
    out[4] = ARP_HLEN_ETH;
    out[5] = ARP_PLEN_IPV4;
    put_be16(out + 6, oper);
    memcpy(out + 8, sha, NET_MAC_LEN);
    put_be32(out + 14, spa);
    memcpy(out + 18, tha, NET_MAC_LEN);
    put_be32(out + 24, tpa);
}

bool arp_send_request(const struct net_device *nic, const struct net_config *cfg,
                      uint32_t target_ip, struct net_stats *stats)
{
    static const uint8_t bcast[NET_MAC_LEN] = {0xff, 0xff, 0xff, 0xff, 0xff, 0xff};
    static const uint8_t zero_mac[NET_MAC_LEN] = {0};
    uint8_t packet[ARP_PACKET_LEN];
    encode_arp(packet, ARP_OP_REQUEST, nic->mac, cfg->ip, zero_mac, target_ip);
    return eth_send(nic, bcast, ETH_TYPE_ARP, packet, sizeof(packet), stats);
}

bool arp_handle(const struct net_device *nic, const struct net_config *cfg,
                struct arp_cache *cache, const uint8_t *payload, size_t length,
                uint64_t now, struct net_stats *stats)
{
    if (payload == NULL || length < ARP_PACKET_LEN) {
        if (stats) {
            ++stats->rx_dropped;
        }
        return false;
    }

    uint16_t htype = get_be16(payload + 0);
    uint16_t ptype = get_be16(payload + 2);
    uint8_t hlen = payload[4];
    uint8_t plen = payload[5];
    uint16_t oper = get_be16(payload + 6);
    if (htype != ARP_HTYPE_ETH || ptype != ARP_PTYPE_IPV4 ||
        hlen != ARP_HLEN_ETH || plen != ARP_PLEN_IPV4 ||
        (oper != ARP_OP_REQUEST && oper != ARP_OP_REPLY)) {
        if (stats) {
            ++stats->rx_dropped;
        }
        return false;
    }

    const uint8_t *sha = payload + 8;
    uint32_t spa = get_be32(payload + 14);
    uint32_t tpa = get_be32(payload + 24);
    if (!valid_sender(spa, sha)) {
        if (stats) {
            ++stats->rx_dropped;
        }
        return false;
    }

    arp_insert(cache, spa, sha, now);

    if (oper == ARP_OP_REQUEST && tpa == cfg->ip) {
        uint8_t reply[ARP_PACKET_LEN];
        encode_arp(reply, ARP_OP_REPLY, nic->mac, cfg->ip, sha, spa);
        eth_send(nic, sha, ETH_TYPE_ARP, reply, sizeof(reply), stats);
    }
    return true;
}
