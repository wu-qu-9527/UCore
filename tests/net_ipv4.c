#include "../src/net/byteorder.h"
#include "../src/net/checksum.h"
#include "../src/net/eth.h"
#include "../src/net/ipv4.h"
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

    const uint8_t payload[8] = "hello123";
    uint8_t pkt[NET_MTU];
    size_t len = ipv4_build(pkt, sizeof(pkt), NET_IPV4(10, 0, 2, 2), cfg.ip, IPPROTO_UDP, 7, payload, sizeof(payload));
    assert(len == 28);

    struct ipv4_packet parsed;
    assert(ipv4_parse(&cfg, pkt, len, &parsed, &stats));
    assert(parsed.src_ip == NET_IPV4(10, 0, 2, 2) && parsed.dst_ip == cfg.ip);
    assert(parsed.protocol == IPPROTO_UDP && !parsed.is_broadcast);
    assert(parsed.payload_len == 8 && memcmp(parsed.payload, payload, 8) == 0);

    /* Reject bad version, bad IHL, truncated total_len, bad checksum. */
    uint8_t bad[64];
    memcpy(bad, pkt, len);
    bad[0] = 0x65;
    assert(!ipv4_parse(&cfg, bad, len, &parsed, &stats));

    memcpy(bad, pkt, len);
    bad[0] = 0x44;
    assert(!ipv4_parse(&cfg, bad, len, &parsed, &stats));

    assert(!ipv4_parse(&cfg, pkt, len - 1, &parsed, &stats));

    memcpy(bad, pkt, len);
    bad[19] ^= 1;
    assert(!ipv4_parse(&cfg, bad, len, &parsed, &stats));
    assert(stats.checksum_errors == 1);

    /* Reject fragmented packets (MF=1 and non-zero offset). */
    memcpy(bad, pkt, len);
    put_be16(bad + 6, 0x2000);
    put_be16(bad + 10, 0);
    put_be16(bad + 10, net_checksum(bad, 20));
    assert(!ipv4_parse(&cfg, bad, len, &parsed, &stats));

    memcpy(bad, pkt, len);
    put_be16(bad + 6, 0x0008);
    put_be16(bad + 10, 0);
    put_be16(bad + 10, net_checksum(bad, 20));
    assert(!ipv4_parse(&cfg, bad, len, &parsed, &stats));
    assert(stats.ipv4_frag_dropped == 2);

    /* Accept valid IPv4 options (IHL=6, 24-byte header). */
    uint8_t opt_pkt[32] = {0};
    opt_pkt[0] = 0x46;
    put_be16(opt_pkt + 2, 32);
    opt_pkt[8] = 64;
    opt_pkt[9] = IPPROTO_ICMP;
    put_be32(opt_pkt + 12, NET_IPV4(10, 0, 2, 2));
    put_be32(opt_pkt + 16, cfg.ip);
    put_be16(opt_pkt + 10, net_checksum(opt_pkt, 24));
    memcpy(opt_pkt + 24, payload, 8);
    assert(ipv4_parse(&cfg, opt_pkt, sizeof(opt_pkt), &parsed, &stats));
    assert(parsed.protocol == IPPROTO_ICMP && parsed.payload_len == 8);
    assert(memcmp(parsed.payload, payload, 8) == 0);

    /* Reject wrong destination IP, accept limited broadcast. */
    len = ipv4_build(pkt, sizeof(pkt), NET_IPV4(10, 0, 2, 2), NET_IPV4(10, 0, 2, 99), IPPROTO_UDP, 8, payload, 8);
    assert(!ipv4_parse(&cfg, pkt, len, &parsed, &stats));
    len = ipv4_build(pkt, sizeof(pkt), NET_IPV4(10, 0, 2, 2), 0xffffffffu, IPPROTO_UDP, 9, payload, 8);
    assert(ipv4_parse(&cfg, pkt, len, &parsed, &stats) && parsed.is_broadcast);

    /* TX triggers ARP on miss, then routes remote IP via gateway once cached. */
    assert(ipv4_send(&nic, &cfg, &cache, NET_IPV4(8, 8, 8, 8), IPPROTO_UDP, payload, 8, 100, &stats) == IPV4_TX_ARP_PENDING);
    assert(sent_count == 1 && get_be16(sent + 12) == ETH_TYPE_ARP);
    assert(get_be32(sent + 14 + 24) == cfg.gateway);

    const uint8_t gw_mac[6] = {0x52, 0x54, 0x00, 0xaa, 0xbb, 0xcc};
    arp_insert(&cache, cfg.gateway, gw_mac, 101);
    assert(ipv4_send(&nic, &cfg, &cache, NET_IPV4(8, 8, 8, 8), IPPROTO_UDP, payload, 8, 102, &stats) == IPV4_TX_OK);
    assert(sent_count == 2 && memcmp(sent, gw_mac, 6) == 0 && get_be16(sent + 12) == ETH_TYPE_IPV4);
    assert(sent_len == NET_ETH_HEADER_LEN + 28);
    return 0;
}
