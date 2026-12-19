#include "mmio.h"

/* volatile 保留单次寄存器访问。首版用完整屏障约束两侧的内存与设备访问顺序。 */
static inline void io_fence(void)
{
    asm volatile("fence iorw, iorw" ::: "memory");
}

uint32_t mmio_read32(uintptr_t address)
{
    io_fence();
    uint32_t value = *(const volatile uint32_t *)address;
    io_fence();
    return value;
}

void mmio_write32(uintptr_t address, uint32_t value)
{
    io_fence();
    *(volatile uint32_t *)address = value;
    io_fence();
}
