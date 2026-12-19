#ifndef UCORE_VIRTIO_MMIO_H
#define UCORE_VIRTIO_MMIO_H

#include "memory_map.h"

/* 返回首个现代 VirtIO 块设备在虚拟窗口表中的下标。未找到时返回 windows->count。 */
size_t virtio_mmio_find_block(const struct memory_map *windows);

#endif
