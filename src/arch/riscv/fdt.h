#ifndef UCORE_RISCV_FDT_H
#define UCORE_RISCV_FDT_H

#include "../../memory_map.h"
#include <stdbool.h>

/* 原始字节区间，尚未对齐或合并。reserved 包括 DTB 自身。 */
struct fdt_memory {
    struct memory_map ram;
    struct memory_map reserved;
};

/* 仅在返回 true 时使用解析结果。 */
bool fdt_parse_memory(const void *dtb, struct fdt_memory *memory);

#endif
