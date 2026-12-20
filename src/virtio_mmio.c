#include "virtio_mmio.h"
#include "align.h"
#include "arch/riscv/mmio.h"
#include "arch/riscv/sv39.h"
#include "arch/riscv/timer.h"
#include "page_pool.h"
#include "memory.h"
#include "virtio_ring.h"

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

    VIRTIO_MMIO_QUEUE_SEL = 0x030,     /* 只写，选择后续寄存器操作的队列。 */
    VIRTIO_MMIO_QUEUE_NUM_MAX = 0x034, /* 只读，最大描述符数，0 表示队列不存在。 */
    VIRTIO_MMIO_QUEUE_NUM = 0x038,     /* 只写，驱动选定的描述符数。 */
    VIRTIO_MMIO_QUEUE_READY = 0x044,   /* 读写，写 1 后设备可以访问队列。 */
    VIRTIO_MMIO_QUEUE_NOTIFY = 0x050,     /* 写队列号，通知设备读取可用环。 */
    VIRTIO_MMIO_INTERRUPT_STATUS = 0x060, /* 读取待确认的队列和配置事件。 */
    VIRTIO_MMIO_INTERRUPT_ACK = 0x064,    /* 写 1 确认对应事件。 */
    VIRTIO_MMIO_STATUS = 0x070,            /* 读写，记录初始化状态，写 0 复位设备。 */
    /* 队列物理地址只写，低 32 位在下列偏移，高 32 位紧随其后。 */
    VIRTIO_MMIO_QUEUE_DESC_LOW = 0x080,   /* 描述符表。 */
    VIRTIO_MMIO_QUEUE_DRIVER_LOW = 0x090, /* 驱动发布请求的可用环。 */
    VIRTIO_MMIO_QUEUE_DEVICE_LOW = 0x0a0, /* 设备报告完成的已用环。 */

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
    STATUS_DRIVER_OK = 1 << 2,          /* 队列已就绪，驱动可以提交请求。 */
    STATUS_FEATURES_OK = 1 << 3,        /* 驱动已选定特性，需回读确认设备未清除此位。 */
    STATUS_DEVICE_NEEDS_RESET = 1 << 6, /* 设备报告内部错误，要求驱动复位。 */
    STATUS_FAILED = 1 << 7,             /* 驱动报告初始化失败，放弃使用该设备。 */

    /* 块设备特性低 32 位（SEL = 0）。 */
    VIRTIO_BLK_F_RO = 1 << 5,    /* 设备只读，驱动不能提交写请求。 */
    VIRTIO_BLK_F_FLUSH = 1 << 9, /* 设备支持刷新写缓存。 */

    /* 通用特性 VIRTIO_F_VERSION_1 表示设备遵循 VirtIO 1.0 或更高版本。
     * 它的全局位号为 32，对应高 32 位（SEL = 1）中的第 0 位。 */
    VIRTIO_F_VERSION_1_HIGH = 1 << 0,

    /* 按 QEMU virt 的时基换算，等待复位和重读配置各限时 100 ms。 */
    TIMEOUT_TICKS = QEMU_VIRT_TIMEBASE_HZ / 10,
};

/* 单个块设备使用队列 0。一次请求占用三个描述符，最小可用的 2 的幂为 4。 */
enum {
    DESC_PAGE,
    AVAIL_PAGE,
    USED_PAGE,
    REQUEST_PAGE,
    QUEUE_PAGES,
};

/* VirtIO 1.2 §2.7。两种环的大小均包含末尾的可选事件字段。 */
_Static_assert(QUEUE_SIZE >= 3 && (QUEUE_SIZE & (QUEUE_SIZE - 1)) == 0, "Invalid queue size");
_Static_assert(sizeof(struct virtq_desc) * QUEUE_SIZE <= SV39_PAGE_SIZE, "Descriptor table exceeds one page");
_Static_assert(sizeof(struct virtq_avail) <= SV39_PAGE_SIZE, "Available ring exceeds one page");
_Static_assert(sizeof(struct virtq_used) <= SV39_PAGE_SIZE, "Used ring exceeds one page");
_Static_assert(sizeof(struct virtio_request) <= SV39_PAGE_SIZE, "Block request exceeds one page");

static struct {
    uintptr_t base;
    uintptr_t pages[QUEUE_PAGES];
    struct virtio_block_info info;
    uint16_t completed;
    enum {
        QUEUE_IDLE,       /* 没有已发布的队列。 */
        QUEUE_PUBLISHED,  /* 设备可能访问队列，复位成功前禁止回收。 */
        QUEUE_RUNNING,    /* 已确认 DRIVER_OK，可以提交请求。 */
    } state;
} queue;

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
    if (queue.state != QUEUE_IDLE || info == NULL ||
        !valid_window(window, VIRTIO_MMIO_CONFIG + sizeof(uint64_t))) {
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

    /* 只协商已实现的只读与刷新特性。 */
    set_driver_features(base, 0, low & (VIRTIO_BLK_F_RO | VIRTIO_BLK_F_FLUSH));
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
    queue.info = (struct virtio_block_info){
        .sectors = sectors,
        .read_only = (low & VIRTIO_BLK_F_RO) != 0,
        .flush_offered = (low & VIRTIO_BLK_F_FLUSH) != 0,
    };
    *info = queue.info;
    return true;

fail:
    /* 在设备的实际状态上追加 FAILED，避免把设备刚清除的 FEATURES_OK 写回去。 */
    status = mmio_read32(base + VIRTIO_MMIO_STATUS);
    mmio_write32(base + VIRTIO_MMIO_STATUS, status | STATUS_FAILED);
    return false;
}

static void free_queue_pages(void)
{
    for (size_t i = QUEUE_PAGES; i > 0; --i) {
        uintptr_t page = queue.pages[i - 1];
        if (page != 0) {
            page_free(page);
            queue.pages[i - 1] = 0;
        }
    }
}

bool virtio_mmio_stop_block(void)
{
    if (queue.state == QUEUE_IDLE) {
        return true;
    }

    /* 先禁止提交。即使复位超时也保留物理页及其地址，避免 DMA 写入已复用的页。 */
    queue.state = QUEUE_PUBLISHED;
    if (!reset_device(queue.base)) {
        return false;
    }
    free_queue_pages();
    queue.state = QUEUE_IDLE;
    return true;
}

static void write_queue_address(uintptr_t reg, uint64_t pa)
{
    mmio_write32(reg, (uint32_t)pa);
    mmio_write32(reg + 4, (uint32_t)(pa >> 32));
}

bool virtio_mmio_start_block(struct memory_range window)
{
    if (queue.state != QUEUE_IDLE || !valid_window(window, VIRTIO_MMIO_CONFIG + sizeof(uint64_t))) {
        return false;
    }

    uintptr_t base = window.start;
    uint32_t status = STATUS_ACKNOWLEDGE | STATUS_DRIVER | STATUS_FEATURES_OK;
    if (mmio_read32(base + VIRTIO_MMIO_STATUS) != status) {
        return false;
    }
    mmio_write32(base + VIRTIO_MMIO_QUEUE_SEL, 0);
    if (mmio_read32(base + VIRTIO_MMIO_QUEUE_READY) != 0 ||
        mmio_read32(base + VIRTIO_MMIO_QUEUE_NUM_MAX) < QUEUE_SIZE) {
        goto fail;
    }

    /* 页池返回清零的物理页。整页对齐同时满足描述符表、可用环、已用环的
     * 16、2、4 字节对齐要求，两个环的初始索引均为 0。 */
    for (size_t i = 0; i < QUEUE_PAGES; ++i) {
        queue.pages[i] = page_alloc();
        if (queue.pages[i] == 0 || !is_aligned(queue.pages[i], SV39_PAGE_SIZE)) {
            goto fail;
        }
    }

    queue.base = base;
    queue.completed = 0;
    mmio_write32(base + VIRTIO_MMIO_QUEUE_NUM, QUEUE_SIZE);
    write_queue_address(base + VIRTIO_MMIO_QUEUE_DESC_LOW, queue.pages[DESC_PAGE]);
    write_queue_address(base + VIRTIO_MMIO_QUEUE_DRIVER_LOW, queue.pages[AVAIL_PAGE]);
    write_queue_address(base + VIRTIO_MMIO_QUEUE_DEVICE_LOW, queue.pages[USED_PAGE]);

    /* 写出 QueueReady 后，即使回读失败，也必须先复位才能回收页。 */
    queue.state = QUEUE_PUBLISHED;
    mmio_write32(base + VIRTIO_MMIO_QUEUE_READY, 1);
    if (mmio_read32(base + VIRTIO_MMIO_QUEUE_READY) != 1 ||
        mmio_read32(base + VIRTIO_MMIO_STATUS) != status) {
        virtio_mmio_stop_block();
        return false;
    }
    status |= STATUS_DRIVER_OK;
    mmio_write32(base + VIRTIO_MMIO_STATUS, status);
    if (mmio_read32(base + VIRTIO_MMIO_STATUS) != status) {
        virtio_mmio_stop_block();
        return false;
    }
    queue.state = QUEUE_RUNNING;
    return true;

fail:
    /* 尚未发布队列，已分配的页完全由驱动持有。 */
    free_queue_pages();
    status = mmio_read32(base + VIRTIO_MMIO_STATUS);
    mmio_write32(base + VIRTIO_MMIO_STATUS, status | STATUS_FAILED);
    return false;
}

_Static_assert(sizeof(struct virtq_desc) == 16, "Invalid descriptor layout");
_Static_assert(offsetof(struct virtio_request, data) == 16, "Invalid request header");

/* 页池恒等映射，描述符中写入的地址也是设备可见的客体物理地址。 */
static void publish_request(void)
{
    volatile struct virtq_avail *avail = (void *)queue.pages[AVAIL_PAGE];
    avail->ring[queue.completed % QUEUE_SIZE] = 0;
    /* 先发布描述符和环条目，再更新索引。mmio_write32 的屏障保证索引先于通知可见。 */
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    avail->index = (uint16_t)(queue.completed + 1);
    mmio_write32(queue.base + VIRTIO_MMIO_QUEUE_NOTIFY, 0);
}

static bool wait_for_completion(uint32_t expected_length)
{
    volatile struct virtq_used *used = (void *)queue.pages[USED_PAGE];
    uint64_t start = timer_now();
    while (used->index == queue.completed) {
        if (timer_now() - start >= TIMEOUT_TICKS) {
            goto abort;
        }
    }

    /* 设备最后更新 index。观察到变化后，才能消费完成条目和 DMA 写入的数据。 */
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    uint16_t slot = queue.completed % QUEUE_SIZE;
    uint16_t next = (uint16_t)(queue.completed + 1);
    uint32_t events = mmio_read32(queue.base + VIRTIO_MMIO_INTERRUPT_STATUS) & 3;
    if (events != 0) {
        mmio_write32(queue.base + VIRTIO_MMIO_INTERRUPT_ACK, events);
    }
    /* 配置变化时容量可能已过期，停止使用旧配置。 */
    if ((events & 2) || used->index != next || used->ring[slot].id != 0 ||
        used->ring[slot].length != expected_length ||
        (mmio_read32(queue.base + VIRTIO_MMIO_STATUS) & (STATUS_DEVICE_NEEDS_RESET | STATUS_FAILED))) {
        goto abort;
    }
    queue.completed = next;
    return true;

abort:
    virtio_mmio_stop_block();
    return false;
}

enum { BLOCK_IN = 0, BLOCK_OUT = 1, BLOCK_FLUSH = 4 };

static bool submit(uint32_t type, uint64_t sector, void *output, const void *input)
{
    if (queue.state != QUEUE_RUNNING || sector >= queue.info.sectors) {
        return false;
    }
    struct virtio_request *request = (void *)queue.pages[REQUEST_PAGE];
    struct virtq_desc *desc = (void *)queue.pages[DESC_PAGE];
    request->type = type;
    request->reserved = 0;
    request->sector = sector;
    request->status = 0xff;
    /* FLUSH 直接从请求头跳到状态字节。WRITE 的数据由设备读取，只有 IN 设置 WRITE 标志。 */
    desc[0] = (struct virtq_desc){(uintptr_t)request, 16, DESC_NEXT, type == BLOCK_FLUSH ? 2 : 1};
    if (type != BLOCK_FLUSH) {
        uint16_t flags = DESC_NEXT;
        if (type == BLOCK_IN) {
            flags |= DESC_WRITE;
        } else {
            memcpy(request->data, input, SECTOR_SIZE);
        }
        desc[1] = (struct virtq_desc){(uintptr_t)request->data, SECTOR_SIZE, flags, 2};
    }
    desc[2] = (struct virtq_desc){(uintptr_t)&request->status, 1, DESC_WRITE, 0};
    publish_request();
    /* 已用长度只计算设备写回的字节。 */
    if (!wait_for_completion(type == BLOCK_IN ? SECTOR_SIZE + 1 : 1) || request->status != 0) {
        return false;
    }
    if (type == BLOCK_IN) {
        memcpy(output, request->data, SECTOR_SIZE);
    }
    return true;
}

static bool read_sector(void *context, uint64_t sector, void *data)
{
    (void)context;
    return data && submit(BLOCK_IN, sector, data, NULL);
}

static bool write_sector(void *context, uint64_t sector, const void *data)
{
    (void)context;
    return data && !queue.info.read_only && submit(BLOCK_OUT, sector, NULL, data);
}

static bool flush(void *context)
{
    (void)context;
    return queue.info.flush_offered && submit(BLOCK_FLUSH, 0, NULL, NULL);
}

struct block_device virtio_block_device(void)
{
    return (struct block_device){
        .sectors = queue.info.sectors,
        .read_only = queue.info.read_only,
        .read_sector = read_sector,
        .write_sector = write_sector,
        .flush = queue.info.flush_offered ? flush : NULL,
    };
}
