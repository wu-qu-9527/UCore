#ifndef UCORE_ALIGN_H
#define UCORE_ALIGN_H

#include <stdbool.h>
#include <stdint.h>

/* 以下函数均要求 alignment 是非零的 2 的幂。 */
static inline bool is_aligned(uintptr_t value, uintptr_t alignment)
{
    return (value & (alignment - 1)) == 0;
}

static inline uintptr_t align_down(uintptr_t value, uintptr_t alignment)
{
    return value & ~(alignment - 1);
}

/* 调用方需确保向上对齐后的结果不超过 UINTPTR_MAX。 */
static inline uintptr_t align_up(uintptr_t value, uintptr_t alignment)
{
    return align_down(value + (alignment - 1), alignment);
}

/* 向上对齐时若发生溢出，返回 false 并保持 result 指向的值不变。 */
static inline bool align_up_checked(uintptr_t value, uintptr_t alignment, uintptr_t *result)
{
    if (value > UINTPTR_MAX - (alignment - 1)) {
        return false;
    }
    *result = align_up(value, alignment);
    return true;
}

#endif
