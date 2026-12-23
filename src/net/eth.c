#include "eth.h"
#include "../memory.h"
#include "byteorder.h"

bool eth_is_broadcast(const uint8_t mac[NET_MAC_LEN])
{
    for (size_t i = 0; i < NET_MAC_LEN; ++i) {
        if (mac[i] != 0xff) {
            return false;
        }
    }
    return true;
}

bool eth_mac_equal(const uint8_t a[NET_MAC_LEN], const uint8_t b[NET_MAC_LEN])
{
    return memcmp(a, b, NET_MAC_LEN) == 0;
}

bool eth_parse(const uint8_t *frame, size_t length, const uint8_t local_mac[NET_MAC_LEN],
               struct eth_frame *out, struct net_stats *stats)
{
    if (frame == NULL || out == NULL || length < NET_ETH_HEADER_LEN || length > NET_MAX_FRAME_LEN) {
        if (stats) {
            ++stats->rx_dropped;
        }
        return false;
    }

    if (!eth_mac_equal(frame, local_mac) && !eth_is_broadcast(frame)) {
        if (stats) {
            ++stats->rx_dropped;
        }
        return false;
    }

    uint16_t ethertype = get_be16(frame + 12);
    if (ethertype != ETH_TYPE_ARP && ethertype != ETH_TYPE_IPV4) {
        if (stats) {
            ++stats->rx_dropped;
        }
        return false;
    }

    memcpy(out->dst, frame, NET_MAC_LEN);
    memcpy(out->src, frame + NET_MAC_LEN, NET_MAC_LEN);
    out->ethertype = ethertype;
    out->payload = frame + NET_ETH_HEADER_LEN;
    out->payload_len = length - NET_ETH_HEADER_LEN;
    return true;
}

static uint8_t tx_frame[NET_MAX_FRAME_LEN];

bool eth_send(const struct net_device *nic, const uint8_t dst_mac[NET_MAC_LEN],
              uint16_t ethertype, const void *payload, size_t payload_len,
              struct net_stats *stats)
{
    if (nic == NULL || nic->send == NULL || dst_mac == NULL || payload_len > NET_MTU ||
        (payload_len > 0 && payload == NULL)) {
        if (stats) {
            ++stats->tx_errors;
        }
        return false;
    }

    memcpy(tx_frame, dst_mac, NET_MAC_LEN);
    memcpy(tx_frame + NET_MAC_LEN, nic->mac, NET_MAC_LEN);
    put_be16(tx_frame + 12, ethertype);
    if (payload_len > 0) {
        memcpy(tx_frame + NET_ETH_HEADER_LEN, payload, payload_len);
    }

    bool ok = nic->send(nic->context, tx_frame, NET_ETH_HEADER_LEN + payload_len);
    if (stats) {
        if (ok) {
            ++stats->tx_frames;
        } else {
            ++stats->tx_errors;
        }
    }
    return ok;
}
