#include "virtio_net.h"
#include "align.h"
#include "arch/riscv/mmio.h"
#include "arch/riscv/sv39.h"
#include "arch/riscv/timer.h"
#include "memory.h"
#include "page_pool.h"
#include "virtio_mmio.h"

/* VirtIO 1.2 §5.1 net device features, status, and config layout. */
enum {
    VIRTIO_NET_F_MAC = 1 << 5,
    VIRTIO_NET_F_STATUS = 1 << 16,
    VIRTIO_NET_S_LINK_UP = 1 << 0,

    VIRTIO_NET_QUEUE_RX = 0,
    VIRTIO_NET_QUEUE_TX = 1,

    NET_QUEUE_SIZE = 8,
    NET_DESC_WRITE = 2,
    NET_HDR_LEN = 12,
    NET_BUF_SIZE = 2048,
    NET_TIMEOUT_TICKS = QEMU_VIRT_TIMEBASE_HZ / 10,
};

struct net_virtq_desc {
    uint64_t address;
    uint32_t length;
    uint16_t flags;
    uint16_t next;
};

struct net_virtq_avail {
    uint16_t flags;
    uint16_t index;
    uint16_t ring[NET_QUEUE_SIZE];
    uint16_t used_event;
};

struct net_virtq_used {
    uint16_t flags;
    uint16_t index;
    struct {
        uint32_t id;
        uint32_t length;
    } ring[NET_QUEUE_SIZE];
    uint16_t avail_event;
};

/* With VIRTIO_F_VERSION_1, virtio_net_hdr is always 12 bytes even without MRG_RXBUF. */
struct virtio_net_hdr_v1 {
    uint8_t flags;
    uint8_t gso_type;
    uint16_t hdr_len;
    uint16_t gso_size;
    uint16_t csum_start;
    uint16_t csum_offset;
    uint16_t num_buffers;
};

_Static_assert(sizeof(struct virtio_net_hdr_v1) == NET_HDR_LEN, "virtio_net_hdr must be 12 bytes");
_Static_assert(sizeof(struct net_virtq_desc) == 16, "Invalid net descriptor layout");
_Static_assert(sizeof(struct net_virtq_desc) * NET_QUEUE_SIZE <= SV39_PAGE_SIZE, "RX/TX desc exceeds page");
_Static_assert(sizeof(struct net_virtq_avail) <= SV39_PAGE_SIZE, "RX/TX avail exceeds page");
_Static_assert(sizeof(struct net_virtq_used) <= SV39_PAGE_SIZE, "RX/TX used exceeds page");
_Static_assert(NET_HDR_LEN + NET_MAX_FRAME_LEN <= NET_BUF_SIZE, "RX/TX buffer too small");
_Static_assert((size_t)NET_BUF_SIZE <= (size_t)SV39_PAGE_SIZE, "RX/TX buffer exceeds page");

enum {
    RX_DESC_PAGE = 0,
    RX_AVAIL_PAGE,
    RX_USED_PAGE,
    TX_DESC_PAGE,
    TX_AVAIL_PAGE,
    TX_USED_PAGE,
    TX_BUF_PAGE,
    RX_BUF_FIRST,
    NET_TOTAL_PAGES = RX_BUF_FIRST + NET_QUEUE_SIZE,
};

static struct {
    uintptr_t base;
    uintptr_t pages[NET_TOTAL_PAGES];
    struct virtio_net_info info;
    uint16_t rx_avail_idx;
    uint16_t rx_used_idx;
    uint16_t tx_used_idx;
    enum {
        NET_IDLE,
        NET_PUBLISHED,
        NET_RUNNING,
    } state;
} net_dev;

size_t virtio_mmio_find_net(const struct memory_map *windows)
{
    return virtio_mmio_find_device(windows, VIRTIO_DEVICE_NET);
}

static bool read_config(uintptr_t base, bool status_offered, struct virtio_net_info *info)
{
    uint64_t start = timer_now();
    do {
        uint32_t gen = mmio_read32(base + VIRTIO_MMIO_CONFIG_GENERATION);
        uint32_t w0 = mmio_read32(base + VIRTIO_MMIO_CONFIG);
        uint32_t w1 = mmio_read32(base + VIRTIO_MMIO_CONFIG + 4);
        if (mmio_read32(base + VIRTIO_MMIO_CONFIG_GENERATION) == gen) {
            info->mac[0] = (uint8_t)(w0);
            info->mac[1] = (uint8_t)(w0 >> 8);
            info->mac[2] = (uint8_t)(w0 >> 16);
            info->mac[3] = (uint8_t)(w0 >> 24);
            info->mac[4] = (uint8_t)(w1);
            info->mac[5] = (uint8_t)(w1 >> 8);
            uint16_t link_status = (uint16_t)(w1 >> 16);
            info->status_offered = status_offered;
            info->link_up = status_offered ? (link_status & VIRTIO_NET_S_LINK_UP) != 0 : true;
            return true;
        }
    } while (timer_now() - start < NET_TIMEOUT_TICKS);
    return false;
}

bool virtio_net_negotiate(struct memory_range window, struct virtio_net_info *info)
{
    if (net_dev.state != NET_IDLE || info == NULL ||
        !virtio_mmio_valid_window(window, VIRTIO_MMIO_CONFIG + 8)) {
        return false;
    }

    uintptr_t base = window.start;
    if (!virtio_mmio_reset(base)) {
        return false;
    }

    uint32_t status = VIRTIO_STATUS_ACKNOWLEDGE;
    mmio_write32(base + VIRTIO_MMIO_STATUS, status);
    status |= VIRTIO_STATUS_DRIVER;
    mmio_write32(base + VIRTIO_MMIO_STATUS, status);

    uint32_t low = virtio_mmio_device_features(base, 0);
    uint32_t high = virtio_mmio_device_features(base, 1);
    if (!(high & VIRTIO_F_VERSION_1_HIGH) || !(low & VIRTIO_NET_F_MAC)) {
        goto fail;
    }

    uint32_t accepted_low = low & (VIRTIO_NET_F_MAC | VIRTIO_NET_F_STATUS);
    virtio_mmio_set_driver_features(base, 0, accepted_low);
    virtio_mmio_set_driver_features(base, 1, VIRTIO_F_VERSION_1_HIGH);

    status |= VIRTIO_STATUS_FEATURES_OK;
    mmio_write32(base + VIRTIO_MMIO_STATUS, status);
    uint32_t actual = mmio_read32(base + VIRTIO_MMIO_STATUS);
    if ((actual & status) != status ||
        (actual & (VIRTIO_STATUS_DEVICE_NEEDS_RESET | VIRTIO_STATUS_FAILED))) {
        goto fail;
    }

    struct virtio_net_info parsed = {0};
    if (!read_config(base, (accepted_low & VIRTIO_NET_F_STATUS) != 0, &parsed)) {
        goto fail;
    }

    net_dev.info = parsed;
    *info = parsed;
    return true;

fail:
    status = mmio_read32(base + VIRTIO_MMIO_STATUS);
    mmio_write32(base + VIRTIO_MMIO_STATUS, status | VIRTIO_STATUS_FAILED);
    return false;
}

static void free_pages(void)
{
    for (size_t i = NET_TOTAL_PAGES; i > 0; --i) {
        uintptr_t page = net_dev.pages[i - 1];
        if (page != 0) {
            page_free(page);
            net_dev.pages[i - 1] = 0;
        }
    }
}

bool virtio_net_stop(void)
{
    if (net_dev.state == NET_IDLE) {
        return true;
    }

    net_dev.state = NET_PUBLISHED;
    if (!virtio_mmio_reset(net_dev.base)) {
        return false;
    }
    free_pages();
    net_dev.state = NET_IDLE;
    return true;
}

static bool check_queue_slot(uintptr_t base, uint32_t queue_index)
{
    mmio_write32(base + VIRTIO_MMIO_QUEUE_SEL, queue_index);
    return mmio_read32(base + VIRTIO_MMIO_QUEUE_READY) == 0 &&
           mmio_read32(base + VIRTIO_MMIO_QUEUE_NUM_MAX) >= NET_QUEUE_SIZE;
}

static void program_queue(uintptr_t base, uint32_t queue_index,
                          uintptr_t desc_pa, uintptr_t avail_pa, uintptr_t used_pa)
{
    mmio_write32(base + VIRTIO_MMIO_QUEUE_SEL, queue_index);
    mmio_write32(base + VIRTIO_MMIO_QUEUE_NUM, NET_QUEUE_SIZE);
    virtio_mmio_write_queue_address(base + VIRTIO_MMIO_QUEUE_DESC_LOW, desc_pa);
    virtio_mmio_write_queue_address(base + VIRTIO_MMIO_QUEUE_DRIVER_LOW, avail_pa);
    virtio_mmio_write_queue_address(base + VIRTIO_MMIO_QUEUE_DEVICE_LOW, used_pa);
    mmio_write32(base + VIRTIO_MMIO_QUEUE_READY, 1);
}

static bool verify_queue_ready(uintptr_t base, uint32_t queue_index, uint32_t expected_status)
{
    mmio_write32(base + VIRTIO_MMIO_QUEUE_SEL, queue_index);
    return mmio_read32(base + VIRTIO_MMIO_QUEUE_READY) == 1 &&
           mmio_read32(base + VIRTIO_MMIO_STATUS) == expected_status;
}

static void populate_rx_queue(void)
{
    struct net_virtq_desc *desc = (void *)net_dev.pages[RX_DESC_PAGE];
    volatile struct net_virtq_avail *avail = (void *)net_dev.pages[RX_AVAIL_PAGE];
    for (uint16_t i = 0; i < NET_QUEUE_SIZE; ++i) {
        desc[i] = (struct net_virtq_desc){
            .address = net_dev.pages[RX_BUF_FIRST + i],
            .length = NET_BUF_SIZE,
            .flags = NET_DESC_WRITE,
            .next = 0,
        };
        avail->ring[i] = i;
    }
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    net_dev.rx_avail_idx = NET_QUEUE_SIZE;
    avail->index = net_dev.rx_avail_idx;
}

bool virtio_net_start(struct memory_range window)
{
    if (net_dev.state != NET_IDLE || !virtio_mmio_valid_window(window, VIRTIO_MMIO_CONFIG + 8)) {
        return false;
    }

    uintptr_t base = window.start;
    uint32_t status = VIRTIO_STATUS_ACKNOWLEDGE | VIRTIO_STATUS_DRIVER | VIRTIO_STATUS_FEATURES_OK;
    if (mmio_read32(base + VIRTIO_MMIO_STATUS) != status) {
        return false;
    }
    if (!check_queue_slot(base, VIRTIO_NET_QUEUE_RX) ||
        !check_queue_slot(base, VIRTIO_NET_QUEUE_TX)) {
        goto fail;
    }

    for (size_t i = 0; i < NET_TOTAL_PAGES; ++i) {
        net_dev.pages[i] = page_alloc();
        if (net_dev.pages[i] == 0 || !is_aligned(net_dev.pages[i], SV39_PAGE_SIZE)) {
            goto fail;
        }
    }

    net_dev.base = base;
    net_dev.rx_avail_idx = 0;
    net_dev.rx_used_idx = 0;
    net_dev.tx_used_idx = 0;
    populate_rx_queue();

    /* Once either queue is marked ready, reset is required before freeing pages. */
    net_dev.state = NET_PUBLISHED;
    program_queue(base, VIRTIO_NET_QUEUE_RX,
                  net_dev.pages[RX_DESC_PAGE], net_dev.pages[RX_AVAIL_PAGE], net_dev.pages[RX_USED_PAGE]);
    if (!verify_queue_ready(base, VIRTIO_NET_QUEUE_RX, status)) {
        virtio_net_stop();
        return false;
    }
    program_queue(base, VIRTIO_NET_QUEUE_TX,
                  net_dev.pages[TX_DESC_PAGE], net_dev.pages[TX_AVAIL_PAGE], net_dev.pages[TX_USED_PAGE]);
    if (!verify_queue_ready(base, VIRTIO_NET_QUEUE_TX, status)) {
        virtio_net_stop();
        return false;
    }

    status |= VIRTIO_STATUS_DRIVER_OK;
    mmio_write32(base + VIRTIO_MMIO_STATUS, status);
    if (mmio_read32(base + VIRTIO_MMIO_STATUS) != status) {
        virtio_net_stop();
        return false;
    }

    /* Notify RX queue only after DRIVER_OK per VirtIO 1.2 §3.1.1. */
    mmio_write32(base + VIRTIO_MMIO_QUEUE_NOTIFY, VIRTIO_NET_QUEUE_RX);
    net_dev.state = NET_RUNNING;
    return true;

fail:
    free_pages();
    status = mmio_read32(base + VIRTIO_MMIO_STATUS);
    mmio_write32(base + VIRTIO_MMIO_STATUS, status | VIRTIO_STATUS_FAILED);
    return false;
}

bool virtio_net_running(void)
{
    return net_dev.state == NET_RUNNING;
}

static bool check_device_health(void)
{
    uint32_t events = mmio_read32(net_dev.base + VIRTIO_MMIO_INTERRUPT_STATUS) & 3;
    if (events != 0) {
        mmio_write32(net_dev.base + VIRTIO_MMIO_INTERRUPT_ACK, events);
    }
    uint32_t status = mmio_read32(net_dev.base + VIRTIO_MMIO_STATUS);
    if ((events & 2) || (status & (VIRTIO_STATUS_DEVICE_NEEDS_RESET | VIRTIO_STATUS_FAILED))) {
        virtio_net_stop();
        return false;
    }
    return true;
}

static bool net_send(void *context, const void *frame, size_t length)
{
    (void)context;
    if (net_dev.state != NET_RUNNING || frame == NULL ||
        length < NET_ETH_HEADER_LEN || length > NET_MAX_FRAME_LEN) {
        return false;
    }

    unsigned char *buf = (void *)net_dev.pages[TX_BUF_PAGE];
    memset(buf, 0, NET_HDR_LEN);
    memcpy(buf + NET_HDR_LEN, frame, length);

    struct net_virtq_desc *desc = (void *)net_dev.pages[TX_DESC_PAGE];
    volatile struct net_virtq_avail *avail = (void *)net_dev.pages[TX_AVAIL_PAGE];
    volatile struct net_virtq_used *used = (void *)net_dev.pages[TX_USED_PAGE];

    uint16_t slot = net_dev.tx_used_idx % NET_QUEUE_SIZE;
    uint16_t next = (uint16_t)(net_dev.tx_used_idx + 1);
    desc[0] = (struct net_virtq_desc){
        .address = net_dev.pages[TX_BUF_PAGE],
        .length = (uint32_t)(NET_HDR_LEN + length),
        .flags = 0,
        .next = 0,
    };
    avail->ring[slot] = 0;
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    avail->index = next;
    mmio_write32(net_dev.base + VIRTIO_MMIO_QUEUE_NOTIFY, VIRTIO_NET_QUEUE_TX);

    uint64_t start = timer_now();
    while (used->index == net_dev.tx_used_idx) {
        if (timer_now() - start >= NET_TIMEOUT_TICKS) {
            virtio_net_stop();
            return false;
        }
    }
    __atomic_thread_fence(__ATOMIC_SEQ_CST);

    if (!check_device_health() || used->index != next || used->ring[slot].id != 0) {
        virtio_net_stop();
        return false;
    }
    net_dev.tx_used_idx = next;
    return true;
}

static void repost_rx(uint16_t id)
{
    volatile struct net_virtq_avail *avail = (void *)net_dev.pages[RX_AVAIL_PAGE];
    uint16_t slot = net_dev.rx_avail_idx % NET_QUEUE_SIZE;
    uint16_t next = (uint16_t)(net_dev.rx_avail_idx + 1);
    avail->ring[slot] = id;
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    net_dev.rx_avail_idx = next;
    avail->index = next;
    mmio_write32(net_dev.base + VIRTIO_MMIO_QUEUE_NOTIFY, VIRTIO_NET_QUEUE_RX);
}

static long net_poll_rx(void *context, void *buffer, size_t capacity)
{
    (void)context;
    if (net_dev.state != NET_RUNNING || buffer == NULL || capacity < NET_ETH_HEADER_LEN) {
        return -1;
    }

    volatile struct net_virtq_used *used = (void *)net_dev.pages[RX_USED_PAGE];
    for (;;) {
        if (!check_device_health()) {
            return -1;
        }
        if (used->index == net_dev.rx_used_idx) {
            return 0;
        }
        __atomic_thread_fence(__ATOMIC_SEQ_CST);
        uint16_t slot = net_dev.rx_used_idx % NET_QUEUE_SIZE;
        uint32_t id = used->ring[slot].id;
        uint32_t total_len = used->ring[slot].length;
        if (id >= NET_QUEUE_SIZE) {
            virtio_net_stop();
            return -1;
        }
        net_dev.rx_used_idx = (uint16_t)(net_dev.rx_used_idx + 1);

        long result = 0;
        if (total_len >= NET_HDR_LEN + NET_ETH_HEADER_LEN &&
            total_len <= NET_HDR_LEN + NET_MAX_FRAME_LEN) {
            size_t frame_len = total_len - NET_HDR_LEN;
            if (frame_len <= capacity) {
                const unsigned char *buf = (const void *)net_dev.pages[RX_BUF_FIRST + id];
                memcpy(buffer, buf + NET_HDR_LEN, frame_len);
                result = (long)frame_len;
            }
        }
        repost_rx((uint16_t)id);
        if (result > 0) {
            return result;
        }
    }
}

struct net_device virtio_net_device(void)
{
    struct net_device handle = {
        .context = NULL,
        .mtu = NET_MTU,
        .link_up = net_dev.info.link_up,
        .send = net_send,
        .poll_rx = net_poll_rx,
    };
    memcpy(handle.mac, net_dev.info.mac, NET_MAC_LEN);
    return handle;
}
