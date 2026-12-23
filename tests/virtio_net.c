#include "../src/arch/riscv/mmio.h"
#include "../src/arch/riscv/sv39.h"
#include "../src/arch/riscv/timer.h"
#include "../src/page_pool.h"
#include "../src/virtio_mmio.h"
#include "../src/virtio_net.h"
#include <assert.h>
#include <string.h>

enum {
    BASE = 0x20000,
    PAGE = SV39_PAGE_SIZE,
    TOTAL_PAGES = 15,
    MAC_F = 1 << 5,
    STATUS_F = 1 << 16,
    FEATURES_OK = 11,
    DRIVER_OK = 15,
    FAILED = 128,
};

static _Alignas(PAGE) unsigned char ram[TOTAL_PAGES * PAGE];
static const struct memory_range window = {BASE, BASE + 0x108};

static struct {
    uint32_t status;
    uint32_t offered[2];
    uint32_t accepted[2];
    uint32_t device_word;
    uint32_t driver_word;
    uint32_t queue_sel;
    uint32_t queue_max[2];
    uint32_t queue_ready[2];
    uint32_t queue_num[2];
    uint64_t desc_pa[2];
    uint64_t avail_pa[2];
    uint64_t used_pa[2];
    uint32_t generation;
    uint32_t cfg[2];
    unsigned int cfg_reads;
    bool jitter_once;
    bool jitter_always;
    bool reset_stuck;
    bool reject_features;
    int reject_ready_queue;
    bool needs_reset;
    bool reject_driver;
    unsigned int resets;
    unsigned int rx_notifies;
    unsigned int ticks;
} dev;

static void reset_mock(void)
{
    memset(&dev, 0, sizeof(dev));
    dev.offered[0] = MAC_F | STATUS_F | 1;
    dev.offered[1] = 1;
    dev.queue_max[0] = 64;
    dev.queue_max[1] = 64;
    dev.cfg[0] = 0x12005452; /* 52:54:00:12 */
    dev.cfg[1] = 0x00015634; /* 34:56, link up = 1 */
    dev.reject_ready_queue = -1;
}

uint64_t timer_now(void)
{
    return ++dev.ticks * (QEMU_VIRT_TIMEBASE_HZ / 1000);
}

uint32_t mmio_read32(uintptr_t address)
{
    switch (address - BASE) {
    case VIRTIO_MMIO_STATUS:
        return dev.status;
    case VIRTIO_MMIO_DEVICE_FEATURES:
        return dev.offered[dev.device_word];
    case VIRTIO_MMIO_QUEUE_NUM_MAX:
        return dev.queue_max[dev.queue_sel];
    case VIRTIO_MMIO_QUEUE_READY:
        return dev.queue_ready[dev.queue_sel];
    case VIRTIO_MMIO_CONFIG_GENERATION:
        return dev.generation;
    case VIRTIO_MMIO_CONFIG:
        ++dev.cfg_reads;
        if (dev.jitter_always || (dev.jitter_once && dev.cfg_reads == 1)) {
            ++dev.generation;
            return 0xdeadbeef;
        }
        return dev.cfg[0];
    case VIRTIO_MMIO_CONFIG + 4:
        return dev.cfg[1];
    default:
        assert(0 && "unexpected net register read");
        return 0;
    }
}

void mmio_write32(uintptr_t address, uint32_t value)
{
    switch (address - BASE) {
    case VIRTIO_MMIO_STATUS:
        if (value == 0) {
            ++dev.resets;
            if (!dev.reset_stuck) {
                dev.status = 0;
                dev.queue_ready[0] = 0;
                dev.queue_ready[1] = 0;
            }
        } else if (value == FEATURES_OK) {
            dev.status = dev.reject_features ? 3 : FEATURES_OK;
        } else if (value == DRIVER_OK) {
            assert(dev.queue_ready[0] && dev.queue_ready[1]);
            dev.status = dev.reject_driver ? FEATURES_OK : DRIVER_OK;
        } else {
            dev.status = value;
        }
        break;
    case VIRTIO_MMIO_DEVICE_FEATURES_SEL:
        assert(value < 2);
        dev.device_word = value;
        break;
    case VIRTIO_MMIO_DRIVER_FEATURES_SEL:
        assert(value < 2);
        dev.driver_word = value;
        break;
    case VIRTIO_MMIO_DRIVER_FEATURES:
        dev.accepted[dev.driver_word] = value;
        break;
    case VIRTIO_MMIO_QUEUE_SEL:
        assert(value < 2);
        dev.queue_sel = value;
        break;
    case VIRTIO_MMIO_QUEUE_NUM:
        dev.queue_num[dev.queue_sel] = value;
        break;
    case VIRTIO_MMIO_QUEUE_DESC_LOW:
        dev.desc_pa[dev.queue_sel] = value;
        break;
    case VIRTIO_MMIO_QUEUE_DESC_LOW + 4:
        dev.desc_pa[dev.queue_sel] |= (uint64_t)value << 32;
        break;
    case VIRTIO_MMIO_QUEUE_DRIVER_LOW:
        dev.avail_pa[dev.queue_sel] = value;
        break;
    case VIRTIO_MMIO_QUEUE_DRIVER_LOW + 4:
        dev.avail_pa[dev.queue_sel] |= (uint64_t)value << 32;
        break;
    case VIRTIO_MMIO_QUEUE_DEVICE_LOW:
        dev.used_pa[dev.queue_sel] = value;
        break;
    case VIRTIO_MMIO_QUEUE_DEVICE_LOW + 4:
        dev.used_pa[dev.queue_sel] |= (uint64_t)value << 32;
        break;
    case VIRTIO_MMIO_QUEUE_READY:
        assert(value == 1);
        if (dev.reject_ready_queue != (int)dev.queue_sel) {
            dev.queue_ready[dev.queue_sel] = 1;
        }
        if (dev.needs_reset) {
            dev.status |= VIRTIO_STATUS_DEVICE_NEEDS_RESET;
        }
        break;
    case VIRTIO_MMIO_QUEUE_NOTIFY:
        assert(dev.status == DRIVER_OK && value == 0);
        ++dev.rx_notifies;
        break;
    default:
        assert(0 && "unexpected net register write");
    }
}

static void test_negotiation(void)
{
    struct virtio_net_info info = {0};
    struct memory_range short_win = {BASE, BASE + 0x107};
    reset_mock();
    assert(!virtio_net_negotiate(short_win, &info));

    reset_mock();
    dev.jitter_once = true;
    assert(virtio_net_negotiate(window, &info));
    assert(dev.cfg_reads == 2);
    assert(dev.accepted[0] == (MAC_F | STATUS_F) && dev.accepted[1] == 1);
    const uint8_t expected[6] = {0x52, 0x54, 0x00, 0x12, 0x34, 0x56};
    assert(memcmp(info.mac, expected, 6) == 0 && info.link_up && info.status_offered);

    reset_mock();
    dev.offered[0] = MAC_F;
    dev.cfg[1] = 0x00005634;
    assert(virtio_net_negotiate(window, &info));
    assert(!info.status_offered && info.link_up);

    reset_mock();
    dev.offered[1] = 0;
    assert(!virtio_net_negotiate(window, &info) && (dev.status & FAILED));

    reset_mock();
    dev.offered[0] = 0;
    assert(!virtio_net_negotiate(window, &info) && (dev.status & FAILED));

    reset_mock();
    dev.reject_features = true;
    assert(!virtio_net_negotiate(window, &info) && (dev.status & FAILED));

    reset_mock();
    dev.status = 1;
    dev.reset_stuck = true;
    assert(!virtio_net_negotiate(window, &info) && dev.ticks >= 100);

    reset_mock();
    dev.jitter_always = true;
    assert(!virtio_net_negotiate(window, &info) && dev.ticks >= 100);
}

static void test_queue_lifecycle(void)
{
    assert(virtio_net_stop());

    /* Inject allocation failure on every page slot. */
    for (size_t avail = 0; avail < TOTAL_PAGES; ++avail) {
        uintptr_t held[TOTAL_PAGES];
        size_t count = 0;
        while (page_pool_available() > avail) {
            held[count++] = page_alloc();
        }
        reset_mock();
        dev.status = FEATURES_OK;
        assert(!virtio_net_start(window));
        assert((dev.status & FAILED) && page_pool_available() == avail);
        while (count > 0) {
            assert(page_free(held[--count]));
        }
    }

    reset_mock();
    dev.status = FEATURES_OK;
    dev.queue_max[1] = 4;
    assert(!virtio_net_start(window) && page_pool_available() == TOTAL_PAGES);

    reset_mock();
    dev.status = FEATURES_OK;
    dev.reject_ready_queue = 0;
    assert(!virtio_net_start(window) && dev.resets == 1 && page_pool_available() == TOTAL_PAGES);

    reset_mock();
    dev.status = FEATURES_OK;
    dev.reject_ready_queue = 1;
    assert(!virtio_net_start(window) && dev.resets == 1 && page_pool_available() == TOTAL_PAGES);

    reset_mock();
    dev.status = FEATURES_OK;
    dev.needs_reset = true;
    assert(!virtio_net_start(window) && dev.resets == 1 && page_pool_available() == TOTAL_PAGES);

    /* Stuck reset must quarantine all DMA pages until a later stop succeeds. */
    reset_mock();
    dev.status = FEATURES_OK;
    dev.reject_driver = true;
    dev.reset_stuck = true;
    assert(!virtio_net_start(window));
    assert(page_pool_available() == 0 && page_alloc() == 0);
    assert(!virtio_net_start(window));
    dev.reset_stuck = false;
    assert(virtio_net_stop() && page_pool_available() == TOTAL_PAGES);

    /* Normal start -> DRIVER_OK -> RX notified -> clean stop. */
    reset_mock();
    dev.status = FEATURES_OK;
    assert(virtio_net_start(window));
    assert(dev.status == DRIVER_OK && dev.rx_notifies == 1 && page_pool_available() == 0);
    assert(dev.queue_num[0] == 8 && dev.queue_num[1] == 8);
    assert(virtio_net_stop() && dev.resets == 1 && page_pool_available() == TOTAL_PAGES);
}

int main(void)
{
    uintptr_t base = (uintptr_t)ram;
    struct memory_map usable = {.ranges = {{base, base + sizeof(ram)}}, .count = 1};
    assert(page_pool_init(&usable));
    test_negotiation();
    test_queue_lifecycle();
    return 0;
}
