#include "../src/net/config.h"
#include "../src/net/eth.h"
#include <assert.h>
#include <string.h>

static uint8_t sent[NET_MAX_FRAME_LEN];
static size_t sent_len;

static bool mock_send(void *context, const void *frame, size_t length)
{
    (void)context;
    assert(length <= sizeof(sent));
    memcpy(sent, frame, length);
    sent_len = length;
    return true;
}

int main(void)
{
    struct net_config cfg = {
        .ip = NET_DEFAULT_IP,
        .netmask = NET_DEFAULT_NETMASK,
        .gateway = NET_DEFAULT_GATEWAY,
    };
    assert(cfg.ip == 0x0a00020f && cfg.netmask == 0xffffff00 && cfg.gateway == 0x0a000202);

    const uint8_t local[6] = {0x52, 0x54, 0x00, 0x12, 0x34, 0x56};
    const uint8_t peer[6] = {0x52, 0x54, 0x00, 0xaa, 0xbb, 0xcc};
    const uint8_t other[6] = {0x02, 0x00, 0x00, 0x00, 0x00, 0x01};
    const uint8_t bcast[6] = {0xff, 0xff, 0xff, 0xff, 0xff, 0xff};
    struct net_device nic = {.mac = {0x52, 0x54, 0x00, 0x12, 0x34, 0x56}, .mtu = NET_MTU, .send = mock_send};
    struct net_stats stats = {0};
    struct eth_frame out;

    /* Too short and too long frames must be rejected. */
    uint8_t big[NET_MAX_FRAME_LEN + 1] = {0};
    assert(!eth_parse(big, 13, local, &out, &stats));
    assert(!eth_parse(big, sizeof(big), local, &out, &stats));

    /* Unrelated unicast MAC must be dropped. */
    uint8_t payload[4] = {1, 2, 3, 4};
    assert(eth_send(&nic, other, ETH_TYPE_IPV4, payload, sizeof(payload), &stats));
    assert(!eth_parse(sent, sent_len, local, &out, &stats));

    /* Unknown EtherType must be dropped. */
    assert(eth_send(&nic, local, 0x86dd, payload, sizeof(payload), &stats));
    assert(!eth_parse(sent, sent_len, local, &out, &stats));

    /* Oversized TX payload must fail. */
    assert(!eth_send(&nic, peer, ETH_TYPE_IPV4, big, NET_MTU + 1, &stats));

    /* Valid unicast and broadcast frames must parse cleanly. */
    assert(eth_send(&nic, local, ETH_TYPE_IPV4, payload, sizeof(payload), &stats));
    assert(eth_parse(sent, sent_len, local, &out, &stats));
    assert(out.ethertype == ETH_TYPE_IPV4 && out.payload_len == 4 && memcmp(out.payload, payload, 4) == 0);

    assert(eth_send(&nic, bcast, ETH_TYPE_ARP, payload, sizeof(payload), &stats));
    assert(eth_parse(sent, sent_len, local, &out, &stats));
    assert(out.ethertype == ETH_TYPE_ARP && eth_is_broadcast(out.dst));
    assert(stats.tx_frames == 4 && stats.tx_errors == 1 && stats.rx_dropped == 4);
    return 0;
}
