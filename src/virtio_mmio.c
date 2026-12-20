#include "virtio_mmio.h"
#include "align.h"
#include "arch/riscv/mmio.h"
#include "arch/riscv/timer.h"

/* VirtIO 1.2 §4.2.2。VIRTIO_MMIO_* 是相对 MMIO 窗口基址的字节偏移。 */
enum {
    VIRTIO_MMIO_MAGIC_VALUE = 0x000, /* 只读，识别 VirtIO MMIO 接口。 */
    VIRTIO_MMIO_VERSION = 0x004,     /* 只读，MMIO 传输版本。 */
    VIRTIO_MMIO_DEVICE_ID = 0x008,   /* 只读，设备类型，0 表示空槽。 */

    /* 先写对应的 SEL 选择一组 32 位特性，再访问 FEATURES。
     * SEL = 0 选择第 0～31 位，SEL = 1 选择第 32～63 位。 */
    VIRTIO_MMIO_DEVICE_FEATURES = 0x010,     /* 只读，设备提供的特性。 */
    VIRTIO_MMIO_DEVICE_FEATURES_SEL = 0x014, /* 只写，选择要读取的组。 */
    VIRTIO_MMIO_DRIVER_FEATURES = 0x020,     /* 只写，驱动接受的特性。 */
    VIRTIO_MMIO_DRIVER_FEATURES_SEL = 0x024, /* 只写，选择要写入的组。 */

    VIRTIO_MMIO_STATUS = 0x070,            /* 读写，记录初始化状态，写 0 复位设备。 */
    VIRTIO_MMIO_CONFIG_GENERATION = 0x0fc, /* 只读，读取配置前后代次不同则重读。 */
    VIRTIO_MMIO_CONFIG = 0x100,            /* 设备专用配置区起点，块设备首字段为 64 位扇区数。 */

    /* 探测时与前三个寄存器的读数依次比较。 */
    VIRTIO_MAGIC = 0x74726976, /* 按小端字节顺序为 ASCII "virt"。 */
    VIRTIO_VERSION_MODERN = 2, /* 现代 MMIO 传输版本。 */
    VIRTIO_DEVICE_BLOCK = 2,   /* 块设备类型编号。 */
};

static bool valid_window(struct memory_range window, size_t required)
{
    return is_aligned(window.start, sizeof(uint32_t)) && window.end > window.start &&
           window.end - window.start >= required;
}

size_t virtio_mmio_find_block(const struct memory_map *windows)
{
    for (size_t i = 0; i < windows->count; ++i) {
        struct memory_range window = windows->ranges[i];
        uintptr_t base = window.start;
        if (!valid_window(window, VIRTIO_MMIO_DEVICE_ID + sizeof(uint32_t))) {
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

enum {
    /* Status 寄存器的位掩码。驱动推进初始化时用按位或保留已有状态。 */
    STATUS_ACKNOWLEDGE = 1 << 0,        /* 驱动已识别设备。 */
    STATUS_DRIVER = 1 << 1,             /* 驱动能够管理该设备。 */
    STATUS_FEATURES_OK = 1 << 3,        /* 驱动已选定特性，需回读确认设备未清除此位。 */
    STATUS_DEVICE_NEEDS_RESET = 1 << 6, /* 设备报告内部错误，要求驱动复位。 */
    STATUS_FAILED = 1 << 7,             /* 驱动报告初始化失败，放弃使用该设备。 */

    /* 块设备特性低 32 位（SEL = 0）。 */
    VIRTIO_BLK_F_RO = 1 << 5,    /* 设备只读，驱动不能提交写请求。 */
    VIRTIO_BLK_F_FLUSH = 1 << 9, /* 设备支持刷新写缓存，当前仅记录该能力。 */

    /* 通用特性 VIRTIO_F_VERSION_1 表示设备遵循 VirtIO 1.0 或更高版本。
     * 它的全局位号为 32，对应高 32 位（SEL = 1）中的第 0 位。 */
    VIRTIO_F_VERSION_1_HIGH = 1 << 0,

    /* 按 QEMU virt 的时基换算，等待复位和重读配置各限时 100 ms。 */
    TIMEOUT_TICKS = QEMU_VIRT_TIMEBASE_HZ / 10,
};

static bool reset_device(uintptr_t base)
{
    mmio_write32(base + VIRTIO_MMIO_STATUS, 0);
    uint64_t start = timer_now();
    while (mmio_read32(base + VIRTIO_MMIO_STATUS) != 0) {
        if (timer_now() - start >= TIMEOUT_TICKS) {
            return false;
        }
    }
    return true;
}

static uint32_t device_features(uintptr_t base, uint32_t word)
{
    mmio_write32(base + VIRTIO_MMIO_DEVICE_FEATURES_SEL, word);
    return mmio_read32(base + VIRTIO_MMIO_DEVICE_FEATURES);
}

static void set_driver_features(uintptr_t base, uint32_t word, uint32_t value)
{
    mmio_write32(base + VIRTIO_MMIO_DRIVER_FEATURES_SEL, word);
    mmio_write32(base + VIRTIO_MMIO_DRIVER_FEATURES, value);
}

/* capacity 是配置区首个字段。两次 32 位读取之间若配置代次变化，丢弃整组结果。 */
static uint64_t read_capacity(uintptr_t base)
{
    uint64_t start = timer_now();
    do {
        uint32_t generation = mmio_read32(base + VIRTIO_MMIO_CONFIG_GENERATION);
        uint32_t low = mmio_read32(base + VIRTIO_MMIO_CONFIG);
        uint32_t high = mmio_read32(base + VIRTIO_MMIO_CONFIG + 4);
        if (mmio_read32(base + VIRTIO_MMIO_CONFIG_GENERATION) == generation) {
            return ((uint64_t)high << 32) | low;
        }
    } while (timer_now() - start < TIMEOUT_TICKS);
    return 0;
}

bool virtio_mmio_negotiate_block(struct memory_range window, struct virtio_block_info *info)
{
    /* 探测时只读到 DeviceID，这里还要确认虚拟窗口覆盖完整的 8 字节容量字段。 */
    if (info == NULL || !valid_window(window, VIRTIO_MMIO_CONFIG + sizeof(uint64_t))) {
        return false;
    }

    uintptr_t base = window.start;
    if (!reset_device(base)) {
        /* 复位超时，设备可能仍在复位中，不能继续写 Status。 */
        return false;
    }

    /* 分两次写入，让设备依次看到驱动已识别设备（1）、已接管设备（3）。 */
    uint32_t status = STATUS_ACKNOWLEDGE;
    mmio_write32(base + VIRTIO_MMIO_STATUS, status);
    status |= STATUS_DRIVER;
    mmio_write32(base + VIRTIO_MMIO_STATUS, status);

    /* 探测时检查的是 MMIO 传输版本，这里还要确认设备支持 VirtIO 1.x 协议。 */
    uint32_t low = device_features(base, 0);
    uint32_t high = device_features(base, 1);
    if (!(high & VIRTIO_F_VERSION_1_HIGH)) {
        goto fail;
    }

    /* 只写回双方都支持的特性。设备声明只读时接受 RO，其余低位清零。
     * 保留原始 low 供下方查询 FLUSH，等实现刷新请求后再协商启用。 */
    set_driver_features(base, 0, low & VIRTIO_BLK_F_RO);
    set_driver_features(base, 1, VIRTIO_F_VERSION_1_HIGH);

    /* 设备可以清除 FEATURES_OK 来拒绝这组特性。回读时检查已设置的位
     * 是否全部保留，同时确认设备没有请求复位或报告失败。 */
    status |= STATUS_FEATURES_OK;
    mmio_write32(base + VIRTIO_MMIO_STATUS, status);
    uint32_t actual = mmio_read32(base + VIRTIO_MMIO_STATUS);
    if ((actual & status) != status || (actual & (STATUS_DEVICE_NEEDS_RESET | STATUS_FAILED))) {
        goto fail;
    }

    /* 配置持续变化导致读取超时也会返回 0，与零容量一样按初始化失败处理。 */
    uint64_t sectors = read_capacity(base);
    if (sectors == 0) {
        goto fail;
    }

    /* 所有检查通过后再填写输出。此时尚未建立请求队列，暂不设置 DRIVER_OK。 */
    *info = (struct virtio_block_info){
        .sectors = sectors,
        .read_only = (low & VIRTIO_BLK_F_RO) != 0,
        .flush_offered = (low & VIRTIO_BLK_F_FLUSH) != 0,
    };
    return true;

fail:
    /* 在设备的实际状态上追加 FAILED，避免把设备刚清除的 FEATURES_OK 写回去。 */
    status = mmio_read32(base + VIRTIO_MMIO_STATUS);
    mmio_write32(base + VIRTIO_MMIO_STATUS, status | STATUS_FAILED);
    return false;
}
