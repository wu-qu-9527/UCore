#ifndef UCORE_NET_CONFIG_H
#define UCORE_NET_CONFIG_H

#include <stdint.h>

#define NET_IPV4(a, b, c, d) \
    (((uint32_t)(a) << 24) | ((uint32_t)(b) << 16) | ((uint32_t)(c) << 8) | (uint32_t)(d))

enum {
    NET_DEFAULT_IP = NET_IPV4(10, 0, 2, 15),
    NET_DEFAULT_NETMASK = NET_IPV4(255, 255, 255, 0),
    NET_DEFAULT_GATEWAY = NET_IPV4(10, 0, 2, 2),
};

struct net_config {
    uint32_t ip;
    uint32_t netmask;
    uint32_t gateway;
};

#endif
