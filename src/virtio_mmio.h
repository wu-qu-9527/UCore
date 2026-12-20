#ifndef UCORE_VIRTIO_MMIO_H
#define UCORE_VIRTIO_MMIO_H

#include "memory_map.h"

/* 返回首个现代 VirtIO 块设备在虚拟窗口表中的下标。未找到时返回 windows->count。 */
size_t virtio_mmio_find_block(const struct memory_map *windows);

struct virtio_block_info {
    uint64_t sectors; /* 容量单位固定为 512 字节。 */
    bool read_only;
    bool flush_offered;
};

/* 对已探测的块设备复位、协商特性并读取容量。成功时停在 FEATURES_OK，失败不修改 info。 */
bool virtio_mmio_negotiate_block(struct memory_range window, struct virtio_block_info *info);

#endif
