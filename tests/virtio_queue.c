#include "../src/arch/riscv/mmio.h"
#include "../src/arch/riscv/sv39.h"
#include "../src/arch/riscv/timer.h"
#include "../src/page_pool.h"
#include "../src/virtio_mmio.h"
#include <assert.h>

enum { BASE = 0x10000, FEATURES_OK = 11, DRIVER_OK = 15, FAILED = 128, PAGE = SV39_PAGE_SIZE };
static const struct memory_range window = {BASE, BASE + 0x108};
static _Alignas(PAGE) unsigned char ram[4 * PAGE];

static struct {
    uint32_t status;
    uint32_t maximum;
    bool selected;
    bool ready;
    bool needs_reset;
    bool reject_ready;
    bool reject_driver;
    bool reset_stuck;
    unsigned int resets;
    unsigned int ticks;
    unsigned int writes;
    uint64_t addresses[3];
} dev;

static void prepare_device(void)
{
    dev.status = FEATURES_OK;
    dev.maximum = 256;
    dev.selected = false;
    dev.ready = false;
    dev.needs_reset = false;
    dev.reject_ready = false;
    dev.reject_driver = false;
    dev.reset_stuck = false;
    dev.resets = 0;
    dev.ticks = 0;
    dev.writes = 0;
}

uint64_t timer_now(void)
{
    return ++dev.ticks * (QEMU_VIRT_TIMEBASE_HZ / 1000);
}

uint32_t mmio_read32(uintptr_t address)
{
    switch (address - BASE) {
    case 0x070:
        return dev.status;
    case 0x044:
        assert(dev.selected);
        return dev.ready;
    case 0x034:
        assert(dev.selected && !dev.ready);
        return dev.maximum;
    default:
        assert(0 && "unexpected queue register read");
        return 0;
    }
}

void mmio_write32(uintptr_t address, uint32_t value)
{
    if (address == BASE + 0x070) {
        if (value == 0) {
            /* 设备看到复位请求时，所有 DMA 页仍须由驱动持有。 */
            assert(page_pool_available() == 0);
            ++dev.resets;
            if (!dev.reset_stuck) {
                dev.status = 0;
                dev.ready = false;
            }
        } else if (value == DRIVER_OK) {
            assert(dev.ready && dev.status == FEATURES_OK);
            dev.status = dev.reject_driver ? FEATURES_OK : DRIVER_OK;
        } else {
            assert(value == (FEATURES_OK | FAILED) && dev.writes == 0);
            dev.status = value;
        }
        return;
    }

    assert(dev.status == FEATURES_OK);
    if (address == BASE + 0x030) {
        assert(!dev.selected && value == 0);
        dev.selected = true;
        return;
    }
    assert(dev.selected && !dev.ready && page_pool_available() == 0);
    /* 只允许设置大小、三组低高地址和 QueueReady，禁止提前通知设备。 */
    static const unsigned int offsets[] = {0x038, 0x080, 0x084, 0x090, 0x094, 0x0a0, 0x0a4, 0x044};
    assert(dev.writes < 8 && address == BASE + offsets[dev.writes]);
    unsigned int step = dev.writes++;
    if (step == 0) {
        assert(value == 4 && value <= dev.maximum);
    } else if (step == 7) {
        assert(value == 1);
        dev.ready = !dev.reject_ready;
        if (dev.needs_reset) {
            dev.status |= 64;
        }
    } else if (step % 2 == 1) {
        dev.addresses[(step - 1) / 2] = value;
    } else {
        dev.addresses[(step - 1) / 2] |= (uint64_t)value << 32;
    }
}

static void test_allocation_failure(void)
{
    /* 依次让第 1、2、3、4 次分配失败。 */
    for (size_t available = 0; available < 4; ++available) {
        uintptr_t held[4];
        size_t count = 0;
        while (page_pool_available() > available) {
            held[count++] = page_alloc();
        }
        prepare_device();
        assert(!virtio_mmio_start_block(window));
        assert(dev.status == (FEATURES_OK | FAILED) && !dev.resets && !dev.writes);
        assert(page_pool_available() == available);
        while (count > 0) {
            assert(page_free(held[--count]));
        }
    }
}

int main(void)
{
    uintptr_t base = (uintptr_t)ram;
    struct memory_map usable = {.ranges = {{base, base + sizeof(ram)}}, .count = 1};
    assert(page_pool_init(&usable));
    assert(virtio_mmio_stop_block());
    prepare_device();
    dev.status = 3;
    assert(!virtio_mmio_start_block(window) && !dev.selected);
    for (unsigned int max = 0; max < 4; ++max) {
        prepare_device();
        dev.maximum = max;
        assert(!virtio_mmio_start_block(window));
        assert(!dev.writes && page_pool_available() == 4);
    }
    prepare_device();
    dev.ready = true;
    assert(!virtio_mmio_start_block(window));
    assert(!dev.writes && page_pool_available() == 4);
    test_allocation_failure();

    prepare_device();
    dev.maximum = 4;
    assert(virtio_mmio_start_block(window));
    assert(dev.status == DRIVER_OK && page_pool_available() == 0);
    assert(!virtio_mmio_start_block(window));
    for (size_t i = 0; i < 3; ++i) {
        assert(dev.addresses[i] == base + PAGE * i);
    }
    for (size_t i = 0; i < sizeof(ram); ++i) {
        assert(ram[i] == 0);
    }
    assert(virtio_mmio_stop_block() && dev.resets == 1 && page_pool_available() == 4);
    assert(virtio_mmio_stop_block() && dev.resets == 1);

    prepare_device();
    dev.reject_ready = true;
    assert(!virtio_mmio_start_block(window));
    assert(dev.resets == 1 && page_pool_available() == 4);

    prepare_device();
    dev.needs_reset = true;
    assert(!virtio_mmio_start_block(window));
    assert(dev.resets == 1 && page_pool_available() == 4);

    prepare_device();
    dev.reject_driver = true;
    dev.reset_stuck = true;
    assert(!virtio_mmio_start_block(window));
    assert(dev.resets == 1 && dev.ticks >= 100);
    assert(page_pool_available() == 0 && page_alloc() == 0);
    assert(!virtio_mmio_start_block(window));
    struct virtio_block_info info;
    assert(!virtio_mmio_negotiate_block(window, &info) && dev.resets == 1);
    dev.reset_stuck = false;
    assert(virtio_mmio_stop_block() && dev.resets == 2 && page_pool_available() == 4);
    /* 回收链表头插，逆序释放后再次分配应保持原顺序。 */
    for (size_t i = 0; i < 4; ++i) {
        assert(page_alloc() == base + PAGE * i);
    }
    return 0;
}
