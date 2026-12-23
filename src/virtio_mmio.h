#ifndef UCORE_VIRTIO_MMIO_H
#define UCORE_VIRTIO_MMIO_H

#include "memory_map.h"
#include "block.h"

/* VirtIO 1.2 §4.2.2 MMIO register offsets and common status/feature bits. */
enum {
    VIRTIO_MMIO_MAGIC_VALUE = 0x000,
    VIRTIO_MMIO_VERSION = 0x004,
    VIRTIO_MMIO_DEVICE_ID = 0x008,
    VIRTIO_MMIO_DEVICE_FEATURES = 0x010,
    VIRTIO_MMIO_DEVICE_FEATURES_SEL = 0x014,
    VIRTIO_MMIO_DRIVER_FEATURES = 0x020,
    VIRTIO_MMIO_DRIVER_FEATURES_SEL = 0x024,
    VIRTIO_MMIO_QUEUE_SEL = 0x030,
    VIRTIO_MMIO_QUEUE_NUM_MAX = 0x034,
    VIRTIO_MMIO_QUEUE_NUM = 0x038,
    VIRTIO_MMIO_QUEUE_READY = 0x044,
    VIRTIO_MMIO_QUEUE_NOTIFY = 0x050,
    VIRTIO_MMIO_INTERRUPT_STATUS = 0x060,
    VIRTIO_MMIO_INTERRUPT_ACK = 0x064,
    VIRTIO_MMIO_STATUS = 0x070,
    VIRTIO_MMIO_QUEUE_DESC_LOW = 0x080,
    VIRTIO_MMIO_QUEUE_DRIVER_LOW = 0x090,
    VIRTIO_MMIO_QUEUE_DEVICE_LOW = 0x0a0,
    VIRTIO_MMIO_CONFIG_GENERATION = 0x0fc,
    VIRTIO_MMIO_CONFIG = 0x100,

    VIRTIO_MAGIC = 0x74726976,
    VIRTIO_VERSION_MODERN = 2,
    VIRTIO_DEVICE_NET = 1,
    VIRTIO_DEVICE_BLOCK = 2,

    VIRTIO_STATUS_ACKNOWLEDGE = 1 << 0,
    VIRTIO_STATUS_DRIVER = 1 << 1,
    VIRTIO_STATUS_DRIVER_OK = 1 << 2,
    VIRTIO_STATUS_FEATURES_OK = 1 << 3,
    VIRTIO_STATUS_DEVICE_NEEDS_RESET = 1 << 6,
    VIRTIO_STATUS_FAILED = 1 << 7,

    /* VIRTIO_F_VERSION_1 (bit 32) lives in feature word 1, bit 0. */
    VIRTIO_F_VERSION_1_HIGH = 1 << 0,
};

bool virtio_mmio_valid_window(struct memory_range window, size_t required);
size_t virtio_mmio_find_device(const struct memory_map *windows, uint32_t device_id);
bool virtio_mmio_reset(uintptr_t base);
uint32_t virtio_mmio_device_features(uintptr_t base, uint32_t word);
void virtio_mmio_set_driver_features(uintptr_t base, uint32_t word, uint32_t value);
void virtio_mmio_write_queue_address(uintptr_t reg, uint64_t pa);

/* 返回首个现代 VirtIO 块设备在虚拟窗口表中的下标。未找到时返回 windows->count。 */
size_t virtio_mmio_find_block(const struct memory_map *windows);

struct virtio_block_info {
    uint64_t sectors; /* 容量单位固定为 512 字节。 */
    bool read_only;
    bool flush_offered;
};

/* 对已探测的块设备复位、协商特性并读取容量。成功时停在 FEATURES_OK，失败不修改 info。 */
bool virtio_mmio_negotiate_block(struct memory_range window, struct virtio_block_info *info);

/* 特性协商成功后，为同一块设备建立队列 0 并设置 DRIVER_OK。 */
bool virtio_mmio_start_block(struct memory_range window);

/* 停止提交并复位设备。复位超时返回 false，队列页保持隔离，可重试复位。 */
bool virtio_mmio_stop_block(void);

/* 仅在队列启动成功后获取，设备停止后接口返回失败。 */
struct block_device virtio_block_device(void);

#endif
