#ifndef UCORE_MEMORY_MAP_H
#define UCORE_MEMORY_MAP_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum { MAX_MEMORY_RANGES = 64 };

struct memory_range {
    uintptr_t start;
    uintptr_t end;
};

struct memory_map {
    struct memory_range ranges[MAX_MEMORY_RANGES];
    size_t count;
};

/* 输入为非空的半开区间。只在边界相接的区间不重叠。 */
static inline bool memory_map_overlaps(const struct memory_map *map, struct memory_range range)
{
    for (size_t i = 0; i < map->count; ++i) {
        if (range.start < map->ranges[i].end && map->ranges[i].start < range.end) {
            return true;
        }
    }
    return false;
}

#endif
