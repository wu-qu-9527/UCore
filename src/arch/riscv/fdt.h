#ifndef UCORE_RISCV_FDT_H
#define UCORE_RISCV_FDT_H

#include <stdbool.h>
#include <stdint.h>

/*
 * 每次回调处理一个物理地址区间 [base, base + size)，size 的单位为字节。
 * 返回 true 继续扫描，返回 false 立即终止扫描并报告失败。
 */
typedef bool (*fdt_memory_visitor)(uint64_t base, uint64_t size, void *context);

/*
 * 扫描启动时传入的设备树二进制数据（dtb）。调用方须提供两个回调和有效的 total_size 指针。
 * visit_ram 接收已启用的内存节点中各个非空 RAM 区间。
 * reserve 接收 DTB 自身占用的区间、内存保留表中的区间和 /reserved-memory 下的静态保留区。
 * context 原样传给两个回调，无需共享状态时可传 NULL。
 *
 * 成功时返回 true，并将各 RAM 区间的字节数之和写入 *total_size，未扣除保留区。
 * 扫描出错、未发现非空 RAM 或回调返回 false 时返回 false，*total_size 保持不变。
 */
bool fdt_scan_memory(const void *dtb, fdt_memory_visitor visit_ram,
                     fdt_memory_visitor reserve, void *context, uint64_t *total_size);

#endif
