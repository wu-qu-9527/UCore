#ifndef UCORE_RISCV_MMIO_H
#define UCORE_RISCV_MMIO_H

#include <stdint.h>

/* 调用方按寄存器定义检查范围和方向，传入已映射、自然对齐的内核虚拟地址。 */
uint32_t mmio_read32(uintptr_t address);
void mmio_write32(uintptr_t address, uint32_t value);

#endif
