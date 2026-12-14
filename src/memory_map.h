#ifndef UCORE_MEMORY_MAP_H
#define UCORE_MEMORY_MAP_H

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

#endif
