#ifndef UCORE_VIRTIO_NET_H
#define UCORE_VIRTIO_NET_H

#include "memory_map.h"
#include "net_dev.h"

struct virtio_net_info {
    uint8_t mac[NET_MAC_LEN];
    bool link_up;
    bool status_offered;
};

/* Return index of the first modern VirtIO net device, or windows->count if absent. */
size_t virtio_mmio_find_net(const struct memory_map *windows);

/* Reset, negotiate VirtIO 1.x net features, and read MAC/link info. Leaves device at FEATURES_OK. */
bool virtio_net_negotiate(struct memory_range window, struct virtio_net_info *info);

/* Allocate RX/TX queues (0 and 1), enable DRIVER_OK, and pre-post RX buffers. */
bool virtio_net_start(struct memory_range window);

/* Stop activity and reset the device. Retains DMA pages if reset times out; safe to retry. */
bool virtio_net_stop(void);

/* Return true when RX/TX queues are active and safe to use. */
bool virtio_net_running(void);

/* Return abstract device handle; send/poll_rx fail cleanly once stopped. */
struct net_device virtio_net_device(void);

#endif
