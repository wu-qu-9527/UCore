#include "net.h"
#include "../memory.h"
#include "eth.h"
#include "ipv4.h"

enum {
    PENDING_TX_LIMIT = 4,
    MAX_POLL_FRAMES = 16,
};

#define PENDING_TX_TTL_TICKS (3ULL * QEMU_VIRT_TIMEBASE_HZ)

struct pending_packet {
    bool active;
    uint32_t dst_ip;
    uint8_t protocol;
    uint16_t length;
    uint64_t queued_at;
    uint8_t data[IPV4_MAX_PAYLOAD];
};

static struct {
    bool ready;
    struct net_device nic;
    struct net_config cfg;
    struct arp_cache arp;
    struct icmp_state icmp;
    struct udp_state udp;
    struct net_stats stats;
    struct pending_packet pending[PENDING_TX_LIMIT];
    uint8_t rx_buf[NET_MAX_FRAME_LEN];
    uint8_t tx_buf[IPV4_MAX_PAYLOAD];
} net_stack;

void net_init(struct net_device nic)
{
    memset(&net_stack, 0, sizeof(net_stack));
    net_stack.nic = nic;
    net_stack.cfg = (struct net_config){
        .ip = NET_DEFAULT_IP,
        .netmask = NET_DEFAULT_NETMASK,
        .gateway = NET_DEFAULT_GATEWAY,
    };
    arp_reset(&net_stack.arp);
    icmp_reset(&net_stack.icmp);
    udp_reset(&net_stack.udp);
    net_stack.ready = (nic.send != NULL && nic.poll_rx != NULL);
}

void net_shutdown(void)
{
    net_stack.ready = false;
}

bool net_is_ready(void)
{
    return net_stack.ready;
}

void net_configure(uint32_t ip, uint32_t netmask, uint32_t gateway)
{
    net_stack.cfg.ip = ip;
    net_stack.cfg.netmask = netmask;
    net_stack.cfg.gateway = gateway;
}

struct net_config net_get_config(void)
{
    return net_stack.cfg;
}

struct net_stats net_get_stats(void)
{
    return net_stack.stats;
}

static bool send_or_queue(uint32_t dst_ip, uint8_t protocol, const void *payload,
                          size_t length, uint64_t now)
{
    enum ipv4_tx_status status = ipv4_send(&net_stack.nic, &net_stack.cfg, &net_stack.arp,
                                           dst_ip, protocol, payload, length, now, &net_stack.stats);
    if (status == IPV4_TX_OK) {
        return true;
    }
    if (status != IPV4_TX_ARP_PENDING || length > IPV4_MAX_PAYLOAD) {
        return false;
    }
    for (size_t i = 0; i < PENDING_TX_LIMIT; ++i) {
        struct pending_packet *slot = &net_stack.pending[i];
        if (!slot->active) {
            slot->active = true;
            slot->dst_ip = dst_ip;
            slot->protocol = protocol;
            slot->length = (uint16_t)length;
            slot->queued_at = now;
            memcpy(slot->data, payload, length);
            return true;
        }
    }
    ++net_stack.stats.tx_errors;
    return false;
}

static void flush_pending(uint64_t now)
{
    for (size_t i = 0; i < PENDING_TX_LIMIT; ++i) {
        struct pending_packet *slot = &net_stack.pending[i];
        if (!slot->active) {
            continue;
        }
        if (now - slot->queued_at >= PENDING_TX_TTL_TICKS) {
            slot->active = false;
            ++net_stack.stats.tx_errors;
            continue;
        }
        uint32_t next_hop = arp_next_hop(&net_stack.cfg, slot->dst_ip);
        uint8_t mac[NET_MAC_LEN];
        if (!arp_lookup(&net_stack.arp, next_hop, now, mac, NULL)) {
            continue;
        }
        ipv4_send(&net_stack.nic, &net_stack.cfg, &net_stack.arp,
                  slot->dst_ip, slot->protocol, slot->data, slot->length, now, &net_stack.stats);
        slot->active = false;
    }
}

static void handle_frame(const uint8_t *frame, size_t length, uint64_t now)
{
    ++net_stack.stats.rx_frames;
    struct eth_frame eth;
    if (!eth_parse(frame, length, net_stack.nic.mac, &eth, &net_stack.stats)) {
        return;
    }
    if (eth.ethertype == ETH_TYPE_ARP) {
        if (arp_handle(&net_stack.nic, &net_stack.cfg, &net_stack.arp,
                       eth.payload, eth.payload_len, now, &net_stack.stats)) {
            flush_pending(now);
        }
        return;
    }
    if (eth.ethertype == ETH_TYPE_IPV4) {
        struct ipv4_packet ip;
        if (!ipv4_parse(&net_stack.cfg, eth.payload, eth.payload_len, &ip, &net_stack.stats)) {
            return;
        }
        if (ip.protocol == IPPROTO_ICMP) {
            size_t reply_len = 0;
            uint32_t reply_ip = 0;
            if (icmp_handle(&net_stack.icmp, &ip, net_stack.tx_buf, sizeof(net_stack.tx_buf),
                            &reply_len, &reply_ip, &net_stack.stats)) {
                if (send_or_queue(reply_ip, IPPROTO_ICMP, net_stack.tx_buf, reply_len, now)) {
                    ++net_stack.stats.icmp_echo_tx;
                }
            }
        } else if (ip.protocol == IPPROTO_UDP) {
            udp_handle(&net_stack.udp, &ip, &net_stack.stats);
        } else {
            ++net_stack.stats.rx_dropped;
        }
    }
}

unsigned int net_poll(uint64_t now)
{
    if (!net_stack.ready) {
        return 0;
    }
    unsigned int handled = 0;
    for (unsigned int i = 0; i < MAX_POLL_FRAMES; ++i) {
        long n = net_stack.nic.poll_rx(net_stack.nic.context, net_stack.rx_buf, sizeof(net_stack.rx_buf));
        if (n < 0) {
            net_stack.ready = false;
            break;
        }
        if (n == 0) {
            break;
        }
        handle_frame(net_stack.rx_buf, (size_t)n, now);
        ++handled;
    }
    flush_pending(now);
    return handled;
}

int net_udp_open(void)
{
    return net_stack.ready ? udp_socket_open(&net_stack.udp) : -1;
}

void net_udp_close(int handle)
{
    udp_socket_close(&net_stack.udp, handle);
}

int net_udp_bind(int handle, uint32_t ip, uint16_t port)
{
    return udp_socket_bind(&net_stack.udp, handle, ip, port);
}

bool net_udp_has_data(int handle)
{
    return udp_socket_has_data(&net_stack.udp, handle);
}

long net_udp_recv(int handle, void *out, size_t capacity, uint32_t *src_ip, uint16_t *src_port)
{
    return udp_socket_recv(&net_stack.udp, handle, out, capacity, src_ip, src_port);
}

bool net_udp_send(int handle, uint32_t dst_ip, uint16_t dst_port,
                  const void *payload, size_t length, uint64_t now)
{
    if (!net_stack.ready) {
        return false;
    }
    size_t udp_len = udp_build(&net_stack.udp, handle, net_stack.cfg.ip, dst_ip, dst_port,
                               payload, length, net_stack.tx_buf, sizeof(net_stack.tx_buf));
    if (udp_len == 0) {
        return false;
    }
    if (send_or_queue(dst_ip, IPPROTO_UDP, net_stack.tx_buf, udp_len, now)) {
        ++net_stack.stats.udp_tx;
        return true;
    }
    return false;
}

int net_icmp_open(void)
{
    return net_stack.ready ? icmp_socket_open(&net_stack.icmp) : -1;
}

void net_icmp_close(int handle)
{
    icmp_socket_close(&net_stack.icmp, handle);
}

bool net_icmp_has_data(int handle)
{
    return icmp_socket_has_data(&net_stack.icmp, handle);
}

long net_icmp_recv(int handle, void *out, size_t capacity, uint32_t *src_ip)
{
    return icmp_socket_recv(&net_stack.icmp, handle, out, capacity, src_ip);
}

bool net_icmp_send_echo(int handle, uint32_t dst_ip, const void *payload, size_t length, uint64_t now)
{
    if (!net_stack.ready) {
        return false;
    }
    size_t icmp_len = icmp_build_echo(&net_stack.icmp, handle, payload, length,
                                      net_stack.tx_buf, sizeof(net_stack.tx_buf));
    if (icmp_len == 0) {
        return false;
    }
    if (send_or_queue(dst_ip, IPPROTO_ICMP, net_stack.tx_buf, icmp_len, now)) {
        ++net_stack.stats.icmp_echo_tx;
        return true;
    }
    return false;
}
