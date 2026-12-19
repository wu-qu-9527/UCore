#include "../src/arch/riscv/mmio.h"
#include "../src/virtio_mmio.h"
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

/* 按访问顺序模拟寄存器。越界、重复读取或错误的偏移都会触发断言。 */
uint32_t mmio_read32(uintptr_t address)
{
    size_t index = address / 0x1000;
    assert(index < 6 && reads[index] < 3);
    assert(address % 0x1000 == 4 * reads[index]);
    return registers[index][reads[index]++];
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
    return 0;
}
