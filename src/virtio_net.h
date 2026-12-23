#ifndef UCORE_VIRTIO_NET_H
#define UCORE_VIRTIO_NET_H

#include "memory_map.h"
#include "net_dev.h"

/* Return index of the first modern VirtIO net device, or windows->count if absent. */
size_t virtio_mmio_find_net(const struct memory_map *windows);

#endif
