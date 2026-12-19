#include "virtio_mmio.h"
#include "align.h"
#include "arch/riscv/mmio.h"

/* VirtIO 1.2 §4.2.2，偏移单位为字节。 */
enum {
    VIRTIO_MMIO_MAGIC_VALUE = 0x000,
    VIRTIO_MMIO_VERSION = 0x004,
    VIRTIO_MMIO_DEVICE_ID = 0x008,
    VIRTIO_MAGIC = 0x74726976,
    VIRTIO_VERSION_MODERN = 2,
    VIRTIO_DEVICE_BLOCK = 2,
};

size_t virtio_mmio_find_block(const struct memory_map *windows)
{
    for (size_t i = 0; i < windows->count; ++i) {
        struct memory_range window = windows->ranges[i];
        uintptr_t base = window.start;
        if (!is_aligned(base, sizeof(uint32_t)) || window.end <= base ||
            window.end - base < VIRTIO_MMIO_DEVICE_ID + sizeof(uint32_t)) {
            continue;
        }

        /* 依次验证传输标识和版本，再读设备类型。空槽的 DeviceID 为零。 */
        if (mmio_read32(base + VIRTIO_MMIO_MAGIC_VALUE) == VIRTIO_MAGIC &&
            mmio_read32(base + VIRTIO_MMIO_VERSION) == VIRTIO_VERSION_MODERN &&
            mmio_read32(base + VIRTIO_MMIO_DEVICE_ID) == VIRTIO_DEVICE_BLOCK) {
            return i;
        }
    }
    return windows->count;
}
