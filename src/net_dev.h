#ifndef UCORE_NET_DEV_H
#define UCORE_NET_DEV_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum {
    NET_MAC_LEN = 6,
    NET_ETH_HEADER_LEN = 14,
    NET_MTU = 1500,
    NET_MAX_FRAME_LEN = NET_ETH_HEADER_LEN + NET_MTU,
};

struct net_device {
    void *context;
    uint8_t mac[NET_MAC_LEN];
    uint16_t mtu;
    bool link_up;
    bool (*send)(void *context, const void *frame, size_t length);
    /* Return frame byte length (>0), 0 when no frame is ready, or -1 on error. */
    long (*poll_rx)(void *context, void *buffer, size_t capacity);
};

#endif
