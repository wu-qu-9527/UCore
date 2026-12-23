#include "../src/net/arp.h"
#include "../src/net/byteorder.h"
#include "../src/net/eth.h"
#include <assert.h>
#include <string.h>

static uint8_t sent[NET_MAX_FRAME_LEN];
static size_t sent_len;
static unsigned int sent_count;

static bool mock_send(void *context, const void *frame, size_t length)
{
    (void)context;
    memcpy(sent, frame, length);
    sent_len = length;
    ++sent_count;
    return true;
}

static void build_arp(uint8_t out[ARP_PACKET_LEN], uint16_t oper,
                      const uint8_t sha[6], uint32_t spa,
                      const uint8_t tha[6], uint32_t tpa)
{
    put_be16(out + 0, 1);
    put_be16(out + 2, 0x0800);
    out[4] = 6;
    out[5] = 4;
    put_be16(out + 6, oper);
    memcpy(out + 8, sha, 6);
    put_be32(out + 14, spa);
    memcpy(out + 18, tha, 6);
    put_be32(out + 24, tpa);
}

int main(void)
{
    struct net_config cfg = {
        .ip = NET_DEFAULT_IP,
        .netmask = NET_DEFAULT_NETMASK,
        .gateway = NET_DEFAULT_GATEWAY,
    };
    struct net_device nic = {
        .mac = {0x52, 0x54, 0x00, 0x12, 0x34, 0x56},
        .mtu = NET_MTU,
        .send = mock_send,
    };
    struct arp_cache cache;
    struct net_stats stats = {0};
    arp_reset(&cache);

    assert(arp_next_hop(&cfg, NET_IPV4(10, 0, 2, 2)) == NET_IPV4(10, 0, 2, 2));
    assert(arp_next_hop(&cfg, NET_IPV4(8, 8, 8, 8)) == cfg.gateway);

    const uint8_t peer_mac[6] = {0x52, 0x54, 0x00, 0xaa, 0xbb, 0xcc};
    const uint8_t bcast[6] = {0xff, 0xff, 0xff, 0xff, 0xff, 0xff};
    const uint8_t zero[6] = {0};
    uint8_t pkt[ARP_PACKET_LEN];
    uint8_t out_mac[6];

    /* Malformed length, wrong htype, broadcast sender, zero IP must be dropped. */
    build_arp(pkt, ARP_OP_REQUEST, peer_mac, NET_IPV4(10, 0, 2, 2), zero, cfg.ip);
    assert(!arp_handle(&nic, &cfg, &cache, pkt, 27, 10, &stats));
    put_be16(pkt, 2);
    assert(!arp_handle(&nic, &cfg, &cache, pkt, sizeof(pkt), 10, &stats));
    build_arp(pkt, ARP_OP_REQUEST, bcast, NET_IPV4(10, 0, 2, 2), zero, cfg.ip);
    assert(!arp_handle(&nic, &cfg, &cache, pkt, sizeof(pkt), 10, &stats));
    build_arp(pkt, ARP_OP_REQUEST, peer_mac, 0, zero, cfg.ip);
    assert(!arp_handle(&nic, &cfg, &cache, pkt, sizeof(pkt), 10, &stats));
    assert(sent_count == 0);

    /* Request for another IP is learned but not replied to. */
    build_arp(pkt, ARP_OP_REQUEST, peer_mac, NET_IPV4(10, 0, 2, 99), zero, NET_IPV4(10, 0, 2, 88));
    assert(arp_handle(&nic, &cfg, &cache, pkt, sizeof(pkt), 100, &stats));
    assert(sent_count == 0);
    assert(arp_lookup(&cache, NET_IPV4(10, 0, 2, 99), 100, out_mac, &stats));
    assert(memcmp(out_mac, peer_mac, 6) == 0);

    /* Request for our IP replies with unicast ARP Reply. */
    build_arp(pkt, ARP_OP_REQUEST, peer_mac, NET_IPV4(10, 0, 2, 2), zero, cfg.ip);
    assert(arp_handle(&nic, &cfg, &cache, pkt, sizeof(pkt), 200, &stats));
    assert(sent_count == 1 && sent_len == NET_ETH_HEADER_LEN + ARP_PACKET_LEN);
    assert(memcmp(sent, peer_mac, 6) == 0 && get_be16(sent + 12) == ETH_TYPE_ARP);
    assert(get_be16(sent + 14 + 6) == ARP_OP_REPLY);
    assert(get_be32(sent + 14 + 14) == cfg.ip);
    assert(get_be32(sent + 14 + 24) == NET_IPV4(10, 0, 2, 2));

    /* Entry expires after TTL. */
    assert(!arp_lookup(&cache, NET_IPV4(10, 0, 2, 2), 200 + ARP_TTL_TICKS, out_mac, &stats));

    /* Cache eviction when inserting more than ARP_CACHE_SIZE entries. */
    for (uint32_t i = 1; i <= ARP_CACHE_SIZE + 2; ++i) {
        uint8_t m[6] = {0x02, 0, 0, 0, 0, (uint8_t)i};
        arp_insert(&cache, NET_IPV4(10, 0, 2, i), m, 1000 + i);
    }
    assert(!arp_lookup(&cache, NET_IPV4(10, 0, 2, 1), 2000, out_mac, &stats));
    assert(arp_lookup(&cache, NET_IPV4(10, 0, 2, ARP_CACHE_SIZE + 2), 2000, out_mac, &stats));

    /* Request transmission broadcasts ARP Request. */
    assert(arp_send_request(&nic, &cfg, NET_IPV4(10, 0, 2, 2), &stats));
    assert(eth_is_broadcast(sent) && get_be16(sent + 14 + 6) == ARP_OP_REQUEST);
    return 0;
}
