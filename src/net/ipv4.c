#include "ipv4.h"
#include "../memory.h"
#include "byteorder.h"
#include "checksum.h"
#include "eth.h"

enum {
    IPV4_FLAG_MF = 0x2000,
    IPV4_FRAG_OFFSET_MASK = 0x1fff,
    IPV4_BROADCAST_IP = 0xffffffffu,
};

static uint16_t next_ip_id = 1;
static uint8_t ip_tx_buf[NET_MTU];

bool ipv4_parse(const struct net_config *cfg, const uint8_t *data, size_t length,
                struct ipv4_packet *out, struct net_stats *stats)
{
    if (cfg == NULL || data == NULL || out == NULL || length < IPV4_HEADER_LEN) {
        if (stats) {
            ++stats->rx_dropped;
        }
        return false;
    }

    uint8_t version = data[0] >> 4;
    size_t ihl_bytes = (size_t)(data[0] & 0x0f) * 4;
    if (version != 4 || ihl_bytes < IPV4_HEADER_LEN || ihl_bytes > length) {
        if (stats) {
            ++stats->rx_dropped;
        }
        return false;
    }

    size_t total_len = get_be16(data + 2);
    if (total_len < ihl_bytes || total_len > length) {
        if (stats) {
            ++stats->rx_dropped;
        }
        return false;
    }

    if (net_checksum(data, ihl_bytes) != 0) {
        if (stats) {
            ++stats->checksum_errors;
            ++stats->rx_dropped;
        }
        return false;
    }

    uint16_t flags_frag = get_be16(data + 6);
    if ((flags_frag & (IPV4_FLAG_MF | IPV4_FRAG_OFFSET_MASK)) != 0) {
        if (stats) {
            ++stats->ipv4_frag_dropped;
            ++stats->rx_dropped;
        }
        return false;
    }

    uint32_t dst_ip = get_be32(data + 16);
    bool is_bcast = (dst_ip == IPV4_BROADCAST_IP) ||
                    (cfg->netmask != 0 && dst_ip == (cfg->ip | ~cfg->netmask));
    if (dst_ip != cfg->ip && !is_bcast) {
        if (stats) {
            ++stats->rx_dropped;
        }
        return false;
    }

    out->src_ip = get_be32(data + 12);
    out->dst_ip = dst_ip;
    out->protocol = data[9];
    out->ttl = data[8];
    out->is_broadcast = is_bcast;
    out->payload = data + ihl_bytes;
    out->payload_len = total_len - ihl_bytes;
    return true;
}

size_t ipv4_build(uint8_t *buf, size_t capacity, uint32_t src_ip, uint32_t dst_ip,
                  uint8_t protocol, uint16_t id, const void *payload, size_t payload_len)
{
    if (buf == NULL || payload_len > IPV4_MAX_PAYLOAD || (payload_len > 0 && payload == NULL)) {
        return 0;
    }
    size_t total_len = IPV4_HEADER_LEN + payload_len;
    if (total_len > capacity) {
        return 0;
    }

    buf[0] = 0x45; /* version=4, IHL=5 */
    buf[1] = 0;    /* DSCP/ECN */
    put_be16(buf + 2, (uint16_t)total_len);
    put_be16(buf + 4, id);
    put_be16(buf + 6, 0); /* flags/offset */
    buf[8] = IPV4_DEFAULT_TTL;
    buf[9] = protocol;
    put_be16(buf + 10, 0);
    put_be32(buf + 12, src_ip);
    put_be32(buf + 16, dst_ip);
    put_be16(buf + 10, net_checksum(buf, IPV4_HEADER_LEN));

    if (payload_len > 0) {
        memcpy(buf + IPV4_HEADER_LEN, payload, payload_len);
    }
    return total_len;
}

enum ipv4_tx_status ipv4_send(const struct net_device *nic, const struct net_config *cfg,
                              struct arp_cache *cache, uint32_t dst_ip, uint8_t protocol,
                              const void *payload, size_t payload_len,
                              uint64_t now, struct net_stats *stats)
{
    static const uint8_t bcast_mac[NET_MAC_LEN] = {0xff, 0xff, 0xff, 0xff, 0xff, 0xff};
    uint8_t dst_mac[NET_MAC_LEN];

    if (dst_ip == IPV4_BROADCAST_IP) {
        memcpy(dst_mac, bcast_mac, NET_MAC_LEN);
    } else {
        uint32_t next_hop = arp_next_hop(cfg, dst_ip);
        if (!arp_lookup(cache, next_hop, now, dst_mac, stats)) {
            arp_send_request(nic, cfg, next_hop, stats);
            return IPV4_TX_ARP_PENDING;
        }
    }

    size_t packet_len = ipv4_build(ip_tx_buf, sizeof(ip_tx_buf), cfg->ip, dst_ip,
                                   protocol, next_ip_id++, payload, payload_len);
    if (packet_len == 0) {
        if (stats) {
            ++stats->tx_errors;
        }
        return IPV4_TX_ERROR;
    }

    return eth_send(nic, dst_mac, ETH_TYPE_IPV4, ip_tx_buf, packet_len, stats)
               ? IPV4_TX_OK
               : IPV4_TX_ERROR;
}
