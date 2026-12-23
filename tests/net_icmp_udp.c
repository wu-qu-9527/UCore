#include "../src/net/byteorder.h"
#include "../src/net/checksum.h"
#include "../src/net/eth.h"
#include "../src/net/net.h"
#include <assert.h>
#include <string.h>

enum { RING_CAP = 8 };

static uint8_t tx_frames[RING_CAP][NET_MAX_FRAME_LEN];
static size_t tx_lens[RING_CAP];
static size_t tx_count;

static uint8_t rx_frames[RING_CAP][NET_MAX_FRAME_LEN];
static size_t rx_lens[RING_CAP];
static size_t rx_head, rx_tail, rx_count;

static const uint8_t guest_mac[6] = {0x52, 0x54, 0x00, 0x12, 0x34, 0x56};
static const uint8_t peer_mac[6] = {0x52, 0x54, 0x00, 0xaa, 0xbb, 0xcc};

static bool mock_send(void *context, const void *frame, size_t length)
{
    (void)context;
    assert(tx_count < RING_CAP);
    memcpy(tx_frames[tx_count], frame, length);
    tx_lens[tx_count] = length;
    ++tx_count;
    return true;
}

static long mock_poll_rx(void *context, void *buffer, size_t capacity)
{
    (void)context;
    if (rx_count == 0) {
        return 0;
    }
    size_t len = rx_lens[rx_head];
    assert(len <= capacity);
    memcpy(buffer, rx_frames[rx_head], len);
    rx_head = (rx_head + 1) % RING_CAP;
    --rx_count;
    return (long)len;
}

static void push_rx(const uint8_t *frame, size_t length)
{
    assert(rx_count < RING_CAP);
    memcpy(rx_frames[rx_tail], frame, length);
    rx_lens[rx_tail] = length;
    rx_tail = (rx_tail + 1) % RING_CAP;
    ++rx_count;
}

static void push_eth_ipv4(const uint8_t dst_mac[6], uint32_t src_ip, uint32_t dst_ip,
                          uint8_t proto, const uint8_t *payload, size_t payload_len)
{
    uint8_t frame[NET_MAX_FRAME_LEN];
    memcpy(frame, dst_mac, 6);
    memcpy(frame + 6, peer_mac, 6);
    put_be16(frame + 12, ETH_TYPE_IPV4);
    size_t ip_len = ipv4_build(frame + 14, NET_MTU, src_ip, dst_ip, proto, 1, payload, payload_len);
    assert(ip_len > 0);
    push_rx(frame, 14 + ip_len);
}

static void push_arp_reply(uint32_t sender_ip, const uint8_t sender_mac[6], uint32_t target_ip)
{
    uint8_t frame[14 + ARP_PACKET_LEN] = {0};
    memcpy(frame, guest_mac, 6);
    memcpy(frame + 6, sender_mac, 6);
    put_be16(frame + 12, ETH_TYPE_ARP);
    put_be16(frame + 14 + 0, 1);
    put_be16(frame + 14 + 2, 0x0800);
    frame[14 + 4] = 6;
    frame[14 + 5] = 4;
    put_be16(frame + 14 + 6, ARP_OP_REPLY);
    memcpy(frame + 14 + 8, sender_mac, 6);
    put_be32(frame + 14 + 14, sender_ip);
    memcpy(frame + 14 + 18, guest_mac, 6);
    put_be32(frame + 14 + 24, target_ip);
    push_rx(frame, sizeof(frame));
}

static void test_icmp_flow(void)
{
    int sock = net_icmp_open();
    assert(sock >= 0);

    uint8_t req[12] = {ICMP_TYPE_ECHO_REQUEST, 0, 0, 0, 0x12, 0x34, 0x00, 0x01, 'p', 'i', 'n', 'g'};
    /* First send misses ARP, queues Echo Request, and emits ARP Request. */
    assert(net_icmp_send_echo(sock, NET_IPV4(10, 0, 2, 2), req, sizeof(req), 100));
    assert(tx_count == 1 && get_be16(tx_frames[0] + 12) == ETH_TYPE_ARP);

    /* ARP reply triggers queued ICMP Echo Request automatically! */
    push_arp_reply(NET_IPV4(10, 0, 2, 2), peer_mac, NET_DEFAULT_IP);
    net_poll(110);
    assert(tx_count == 2 && get_be16(tx_frames[1] + 12) == ETH_TYPE_IPV4);
    uint8_t *sent_icmp = tx_frames[1] + 14 + 20;
    assert(sent_icmp[0] == ICMP_TYPE_ECHO_REQUEST);
    uint16_t assigned_id = get_be16(sent_icmp + 4);
    assert(net_checksum(sent_icmp, sizeof(req)) == 0);

    /* Inject matching Echo Reply and verify delivery. */
    uint8_t reply[12];
    memcpy(reply, sent_icmp, sizeof(reply));
    reply[0] = ICMP_TYPE_ECHO_REPLY;
    put_be16(reply + 2, 0);
    put_be16(reply + 2, net_checksum(reply, sizeof(reply)));
    push_eth_ipv4(guest_mac, NET_IPV4(10, 0, 2, 2), NET_DEFAULT_IP, IPPROTO_ICMP, reply, sizeof(reply));
    net_poll(120);
    assert(net_icmp_has_data(sock));
    uint8_t out[32];
    uint32_t src_ip = 0;
    long n = net_icmp_recv(sock, out, sizeof(out), &src_ip);
    assert(n == (long)sizeof(reply) && src_ip == NET_IPV4(10, 0, 2, 2));
    assert(get_be16(out + 4) == assigned_id && memcmp(out + 8, "ping", 4) == 0);

    /* Incoming Echo Request gets Echo Reply; broadcast Echo Request is ignored. */
    tx_count = 0;
    put_be16(req + 2, 0);
    put_be16(req + 2, net_checksum(req, sizeof(req)));
    push_eth_ipv4(guest_mac, NET_IPV4(10, 0, 2, 2), NET_DEFAULT_IP, IPPROTO_ICMP, req, sizeof(req));
    push_eth_ipv4(guest_mac, NET_IPV4(10, 0, 2, 2), 0xffffffffu, IPPROTO_ICMP, req, sizeof(req));
    net_poll(130);
    assert(tx_count == 1 && tx_frames[0][14 + 20] == ICMP_TYPE_ECHO_REPLY);
    assert(net_checksum(tx_frames[0] + 14 + 20, sizeof(req)) == 0);

    /* Bad checksum ICMP dropped. */
    tx_count = 0;
    req[11] ^= 0xff;
    push_eth_ipv4(guest_mac, NET_IPV4(10, 0, 2, 2), NET_DEFAULT_IP, IPPROTO_ICMP, req, sizeof(req));
    net_poll(140);
    assert(tx_count == 0);

    net_icmp_close(sock);
}

static void test_udp_flow(void)
{
    int s1 = net_udp_open();
    int s2 = net_udp_open();
    assert(s1 >= 0 && s2 >= 0);
    assert(net_udp_bind(s1, 0, 5000) == 0);
    assert(net_udp_bind(s2, 0, 5000) == -2); /* port conflict */
    assert(net_udp_bind(s2, 0, 0) == 0);

    /* Zero-length UDP datagram with checksum=0 (RFC 768 optional on IPv4 RX). */
    uint8_t empty_udp[8] = {0x10, 0x00, 0x13, 0x88, 0x00, 0x08, 0x00, 0x00};
    push_eth_ipv4(guest_mac, NET_IPV4(10, 0, 2, 2), NET_DEFAULT_IP, IPPROTO_UDP, empty_udp, sizeof(empty_udp));
    net_poll(200);
    assert(net_udp_has_data(s1));
    uint32_t src_ip = 0;
    uint16_t src_port = 0;
    uint8_t out[UDP_MAX_PAYLOAD];
    assert(net_udp_recv(s1, out, sizeof(out), &src_ip, &src_port) == 0);
    assert(src_ip == NET_IPV4(10, 0, 2, 2) && src_port == 0x1000);

    /* Bad checksum UDP dropped. */
    uint8_t bad_udp[12] = {0x10, 0x00, 0x13, 0x88, 0x00, 0x0c, 0xde, 0xad, 'a', 'b', 'c', 'd'};
    push_eth_ipv4(guest_mac, NET_IPV4(10, 0, 2, 2), NET_DEFAULT_IP, IPPROTO_UDP, bad_udp, sizeof(bad_udp));
    net_poll(210);
    assert(!net_udp_has_data(s1));

    /* Max-size UDP datagram (1472 bytes) TX & RX round-trip. */
    uint8_t big[UDP_MAX_PAYLOAD];
    for (size_t i = 0; i < sizeof(big); ++i) {
        big[i] = (uint8_t)(i & 0xff);
    }
    tx_count = 0;
    assert(net_udp_send(s1, NET_IPV4(10, 0, 2, 2), 9000, big, sizeof(big), 220));
    assert(tx_count == 1 && tx_lens[0] == NET_MAX_FRAME_LEN);
    const uint8_t *sent_udp = tx_frames[0] + 14 + 20;
    assert(get_be16(sent_udp + 0) == 5000 && get_be16(sent_udp + 2) == 9000);
    assert(net_checksum_pseudo(NET_DEFAULT_IP, NET_IPV4(10, 0, 2, 2), IPPROTO_UDP, sent_udp, 8 + sizeof(big)) == 0);

    /* Checksum == 0x0000 encoding -> 0xFFFF. */
    struct udp_state local_udp;
    udp_reset(&local_udp);
    int h = udp_socket_open(&local_udp);
    assert(udp_socket_bind(&local_udp, h, 0, 1) == 0);
    uint8_t zero_pkt[10];
    /* Choose payload making pseudo-header + header sum == 0xffff so ~sum == 0x0000 -> encoded 0xffff. */
    uint8_t probe_hdr[10] = {0x00, 0x01, 0x00, 0x02, 0x00, 0x0a, 0x00, 0x00, 0x00, 0x00};
    uint16_t complement = net_checksum_pseudo(NET_DEFAULT_IP, NET_IPV4(10, 0, 2, 2), IPPROTO_UDP, probe_hdr, sizeof(probe_hdr));
    uint8_t fix_payload[2] = {(uint8_t)(complement >> 8), (uint8_t)complement};
    assert(udp_build(&local_udp, h, NET_DEFAULT_IP, NET_IPV4(10, 0, 2, 2), 2, fix_payload, 2, zero_pkt, sizeof(zero_pkt)) == 10);
    assert(get_be16(zero_pkt + 6) == 0xffffu);

    /* Queue overflow drops packets and increments udp_dropped. */
    struct net_stats before = net_get_stats();
    for (int i = 0; i < UDP_RX_QUEUE + 2; ++i) {
        push_eth_ipv4(guest_mac, NET_IPV4(10, 0, 2, 2), NET_DEFAULT_IP, IPPROTO_UDP, empty_udp, sizeof(empty_udp));
    }
    net_poll(230);
    struct net_stats after = net_get_stats();
    assert(after.udp_dropped == before.udp_dropped + 2);

    /* Closing releases port for reuse. */
    net_udp_close(s1);
    assert(net_udp_bind(s2, 0, 5000) == 0);
    net_udp_close(s2);
}

int main(void)
{
    struct net_device nic = {
        .mtu = NET_MTU,
        .link_up = true,
        .send = mock_send,
        .poll_rx = mock_poll_rx,
    };
    memcpy(nic.mac, guest_mac, 6);
    net_init(nic);
    test_icmp_flow();
    test_udp_flow();
    net_shutdown();
    return 0;
}
