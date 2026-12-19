#ifndef UCORE_RISCV_FDT_H
#define UCORE_RISCV_FDT_H

#include "../../memory_map.h"
#include <stdbool.h>

/* 原始物理区间 [start, end)，尚未按页对齐或合并。 */
struct fdt_info {
    struct memory_map ram;
    struct memory_map reserved;    /* 包括 DTB 自身。 */
    struct memory_map virtio_mmio; /* 按设备树顺序记录，允许为空。 */
};

/* 启动时解析 DTB 并检查 MMIO 与 RAM 不重叠。仅在返回 true 时使用结果。 */
bool fdt_parse(const void *dtb, struct fdt_info *info);

#endif
