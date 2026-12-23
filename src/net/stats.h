#ifndef UCORE_NET_STATS_H
#define UCORE_NET_STATS_H

#include <stdint.h>

struct net_stats {
    uint64_t rx_frames;
    uint64_t tx_frames;
    uint64_t rx_dropped;
    uint64_t tx_errors;
    uint64_t checksum_errors;
    uint64_t arp_hits;
    uint64_t arp_misses;
    uint64_t ipv4_frag_dropped;
    uint64_t icmp_echo_rx;
    uint64_t icmp_echo_tx;
    uint64_t udp_rx;
    uint64_t udp_tx;
    uint64_t udp_dropped;
};

#endif
