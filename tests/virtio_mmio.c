#include "../src/arch/riscv/timer.h"
#include "../src/arch/riscv/mmio.h"
#include "../src/virtio_mmio.h"
#include "../src/virtio_net.h"
#include <assert.h>

enum { MAGIC = 0x74726976 };
static const uint32_t registers[][3] = {
    {0,     2, 2}, /* 错误魔数 */
    {MAGIC, 1, 2}, /* 旧版传输 */
    {MAGIC, 2, 0}, /* 空槽 */
    {MAGIC, 2, 1}, /* 网络设备 */
    {MAGIC, 2, 2}, /* 首个块设备 */
    {MAGIC, 2, 2},
};
static size_t reads[6];

enum { BASE = 0x10000, RO = 1 << 5, FLUSH = 1 << 9, FAILED = 128 };
static const struct memory_range block = {BASE, BASE + 0x108};

struct mock_device {
    uint32_t offered[2];
    uint32_t accepted[2];
    uint32_t device_word;
    uint32_t driver_word;
    uint32_t status;
    size_t step;
    bool reset_stuck;
    bool reject;
    bool changing;
    uint32_t generation;
    unsigned int capacity_reads;
    uint64_t sectors;
    unsigned int milliseconds;
};

static struct mock_device dev;

uint64_t timer_now(void)
{
    return ++dev.milliseconds * (QEMU_VIRT_TIMEBASE_HZ / 1000);
}

void mmio_write32(uintptr_t address, uint32_t value)
{
    static const uint32_t sequence[] = {0, 1, 3, 11};
    switch (address - BASE) {
    case 0x070:
        if (value & FAILED) {
            assert(value == (dev.status | FAILED));
        } else {
            assert(dev.step < 4 && value == sequence[dev.step]);
            ++dev.step;
        }
        dev.status = value;
        if (dev.reject && value == 11) {
            dev.status = 3;
        }
        break;
    case 0x014:
        assert(dev.status == 3 && value < 2);
        dev.device_word = value;
        break;
    case 0x024:
        assert(dev.status == 3 && value < 2);
        dev.driver_word = value;
        break;
    case 0x020:
        assert(dev.status == 3);
        dev.accepted[dev.driver_word] = value;
        break;
    default:
        assert(0 && "unexpected write before queue setup");
    }
}

static uint32_t read_block(uintptr_t offset)
{
    switch (offset) {
    case 0x070:
        return dev.reset_stuck ? 1 : dev.status;
    case 0x010:
        assert(dev.status == 3);
        return dev.offered[dev.device_word];
    case 0x0fc:
        assert(dev.status == 11);
        return dev.generation;
    case 0x100:
        assert(dev.status == 11);
        ++dev.capacity_reads;
        /* 模拟首次读取中途配置变化，旧的低位必须丢弃。 */
        if (dev.changing || dev.capacity_reads == 1) {
            ++dev.generation;
            return 123;
        }
        return (uint32_t)dev.sectors;
    case 0x104:
        assert(dev.status == 11);
        return dev.sectors >> 32;
    default:
        assert(0 && "unexpected register read");
        return 0;
    }
}

/* 按访问顺序模拟寄存器。越界、重复读取或错误的偏移都会触发断言。 */
uint32_t mmio_read32(uintptr_t address)
{
    if (address >= BASE) {
        return read_block(address - BASE);
    }
    size_t index = address / 0x1000;
    assert(index < 6 && reads[index] < 3);
    assert(address % 0x1000 == 4 * reads[index]);
    return registers[index][reads[index]++];
}

static void expect_failure(struct mock_device device)
{
    dev = device;
    struct virtio_block_info info = {.sectors = 42, .read_only = true};
    assert(!virtio_mmio_negotiate_block(block, &info));
    assert(info.sectors == 42 && info.read_only && !info.flush_offered);
    if (dev.reset_stuck) {
        assert(dev.step == 1 && dev.status == 0);
    } else {
        assert(dev.status & FAILED);
    }
    if (dev.reset_stuck || dev.changing) {
        assert(dev.milliseconds >= 100 && dev.milliseconds < 110);
    }
}

static void test_negotiation(void)
{
    struct virtio_block_info info;
    struct memory_range short_window = {BASE, block.end - 1};
    assert(!virtio_mmio_negotiate_block(short_window, &info));
    assert(dev.step == 0);

    dev = (struct mock_device){.offered = {RO | FLUSH | 1, 7}, .sectors = (1ULL << 32) + 7};
    assert(virtio_mmio_negotiate_block(block, &info));
    assert(dev.status == 11 && dev.accepted[0] == (RO | FLUSH) && dev.accepted[1] == 1);
    assert(dev.capacity_reads == 2 && info.sectors == dev.sectors);
    assert(info.read_only && info.flush_offered);

    dev = (struct mock_device){.offered = {0, 1}, .sectors = 16384};
    assert(virtio_mmio_negotiate_block(block, &info));
    assert(info.sectors == 16384 && !info.read_only && !info.flush_offered);

    expect_failure((struct mock_device){.reset_stuck = true});
    expect_failure((struct mock_device){.offered = {1, 0}, .sectors = 1});
    assert(dev.capacity_reads == 0);
    expect_failure((struct mock_device){.offered = {0, 1}, .reject = true, .sectors = 1});
    assert(dev.capacity_reads == 0);
    expect_failure((struct mock_device){.offered = {0, 1}, .changing = true});
    expect_failure((struct mock_device){.offered = {0, 1}, .sectors = 0});
}

int main(void)
{
    struct memory_map windows = {0};
    assert(virtio_mmio_find_block(&windows) == 0);
    /* 这些窗口不能触发任何寄存器访问。 */
    windows.ranges[0] = (struct memory_range){0x6000, 0x600b};
    windows.ranges[1] = (struct memory_range){0x7001, 0x8000};
    windows.ranges[2] = (struct memory_range){0x9000, 0x8000};
    windows.count = 3;
    assert(virtio_mmio_find_block(&windows) == windows.count);
    for (size_t i = 0; i < 6; ++i) {
        uintptr_t base = 0x1000 * i;
        windows.ranges[i] = (struct memory_range){base, base + 12};
    }
    windows.count = 4;
    assert(virtio_mmio_find_block(&windows) == windows.count);
    assert(reads[0] == 1 && reads[1] == 2 && reads[2] == 3 && reads[3] == 3);
    for (size_t i = 0; i < 4; ++i) {
        reads[i] = 0;
    }
    windows.count = 6;
    assert(virtio_mmio_find_block(&windows) == 4);
    assert(reads[4] == 3 && reads[5] == 0);
    for (size_t i = 0; i < 6; ++i) {
        reads[i] = 0;
    }
    assert(virtio_mmio_find_net(&windows) == 3);
    assert(reads[3] == 3 && reads[4] == 0);
    test_negotiation();
    return 0;
}
