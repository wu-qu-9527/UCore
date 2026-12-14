#ifndef UCORE_PAGE_POOL_H
#define UCORE_PAGE_POOL_H

#include "memory_map.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* 启用 Sv39 前使用 boot_memory_build 成功生成的可用内存表初始化页池，仅允许初始化一次。 */
bool page_pool_init(const struct memory_map *usable);

/* Visit the pool's physical ranges, including pages already allocated from them. */
bool page_pool_visit(bool (*visit)(uintptr_t start, uintptr_t end));

/* Return the number of pages available to allocate. */
size_t page_pool_available(void);

/* Allocate a zeroed 4 KiB page, or return zero when the pool is exhausted. */
uintptr_t page_alloc(void);

/* Return an allocated page. The caller must remove any live user mappings first. */
bool page_free(uintptr_t address);

/* 启用分页后，旧版任务代码仍需使用内核镜像内已映射的静态页。 */
enum { PAGE_POOL_PAGE_SIZE = 4096 };

/* Return a zeroed, page-aligned kernel address, or NULL when exhausted. */
void *page_pool_alloc(void);

/* Return false if page is outside the pool, unaligned, or already free. */
bool page_pool_free(void *page);

#endif
