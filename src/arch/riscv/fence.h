#ifndef UCORE_RISCV_FENCE_H
#define UCORE_RISCV_FENCE_H

/* 使当前 hart 后续取指能够看到刚写入内存的指令。 */
static inline void riscv_fence_i(void)
{
    asm volatile("fence.i" ::: "memory");
}

#endif
