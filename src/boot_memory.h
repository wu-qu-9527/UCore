#ifndef UCORE_BOOT_MEMORY_H
#define UCORE_BOOT_MEMORY_H

#include "memory_map.h"
#include <stdbool.h>

/**
 * 为物理页池生成可用内存区间，额外排除 OpenSBI 和内核占用的内存。
 *
 * @param[in]  ram      设备树描述的原始 RAM 区间。
 * @param[in]  reserved DTB 自身及设备树声明的保留区间。
 * @param[out] usable   成功时得到按地址排序、互不重叠且页对齐的可用区间 [start, end)。
 */
bool boot_memory_build(const struct memory_map *ram, const struct memory_map *reserved,
                       struct memory_map *usable);

#endif
