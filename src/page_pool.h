#ifndef UCORE_PAGE_POOL_H
#define UCORE_PAGE_POOL_H

#include "memory_map.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* 从 boot_memory_build 的结果中选取最大的连续区间初始化页池，仅允许初始化一次。 */
bool page_pool_init(const struct memory_map *usable);

/* 返回整个页池的物理地址区间 [start, end)，包括已分配的页。 */
struct memory_range page_pool_range(void);

/* Return the number of pages available to allocate. */
size_t page_pool_available(void);

/* Allocate a zeroed 4 KiB page, or return zero when the pool is exhausted. */
uintptr_t page_alloc(void);

/* Return an allocated page. The caller must remove any live user mappings first. */
bool page_free(uintptr_t address);

#endif
