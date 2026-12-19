#ifndef UCORE_RISCV_SV39_H
#define UCORE_RISCV_SV39_H

#include "../../memory_map.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum {
    SV39_PAGE_SHIFT = 12,
    SV39_PAGE_SIZE = 1 << SV39_PAGE_SHIFT,
    PTE_READ = 1 << 1,
    PTE_WRITE = 1 << 2,
    PTE_EXECUTE = 1 << 3,
    PTE_USER = 1 << 4,
};

/**
 * map / unmap 操作单个 4 KiB 页，带 _range 的版本操作连续的多个页。
 * root 是内核可直接访问的根页表物理地址。va 是虚拟起址，pa 是物理起址，
 * size 是非零字节数，三者均须按页对齐。任务根页表仅允许修改最低的 1 GiB。
 *
 * map 将 [va, va + size) 逐页映射到从 pa 开始的连续物理页，不覆盖已有映射。
 * 调用方提供数据页和 R/W/X/U 权限，W 必须与 R 同时设置。缺少的页表由内核分配。
 * unmap 要求整段都已映射为 4 KiB 页。解除映射后保留空页表，不释放数据页。
 *
 * 调用方须串行访问页表和物理页池。失败时保留原映射，成功后仅同步当前 hart。
 */
bool sv39_map(uintptr_t root, uintptr_t va, uintptr_t pa, unsigned int flags);
bool sv39_unmap(uintptr_t root, uintptr_t va);
bool sv39_map_range(uintptr_t root, uintptr_t va, uintptr_t pa, size_t size, unsigned int flags);
bool sv39_unmap_range(uintptr_t root, uintptr_t va, size_t size);

/* 预检整段后从页池分配清零的数据页并映射。成功后数据页由调用方负责回收。 */
bool sv39_map_zeroed(uintptr_t root, uintptr_t va, size_t size, unsigned int flags);

/* 仅用于 sv39_map_zeroed 创建的独占映射。解除整段映射并归还数据页，保留空页表。 */
bool sv39_unmap_free(uintptr_t root, uintptr_t va, size_t size);

/*
 * 只读转换单个 Sv39 虚拟地址，接受已映射的 4 KiB 叶子项。
 * 成功时 physical_address 包含页内偏移，flags 只含 PTE_READ/WRITE/EXECUTE/USER。
 * 失败时两个输出保持不变。调用方须保证查找期间页表不发生变化。
 */
bool sv39_translate(uintptr_t root, uintptr_t va, uintptr_t *physical_address, unsigned int *flags);

/* 在 Bare 模式下建立内核镜像和页池的恒等映射。成功返回根页表物理地址，失败返回 0。 */
uintptr_t sv39_init(void);

/*
 * sv39_init 后、创建任务前，用内核共享分支映射设备物理区间。
 * mapped 为独立的输出表，成功时按原顺序保存可访问的虚拟字节区间。
 */
bool sv39_map_mmio(const struct memory_map *devices, const struct memory_map *ram,
                   struct memory_map *mapped);

/* 查找空闲的私有页表槽。耗尽时返回越界索引，sv39_init_user 会拒绝它。 */
size_t sv39_free_slot(void);

/* 在 sv39_init 后创建共享内核映射的任务根页表。私有分支初始为空，失败返回 0。 */
uintptr_t sv39_init_user(size_t slot);

/* 先切离该任务的根页表，再调用此函数回收私有页表。代码和栈仍由调用方管理。 */
void sv39_unmap_user(size_t slot);

/* 同步当前 hart 的页表写入和后续地址转换，不影响其他 hart。 */
void sv39_flush(void);

/* 在当前 hart 上启用指定的根页表。成功返回读回并核对过的 satp 值，失败返回 0。 */
uint64_t sv39_enable(uintptr_t root_address);

#endif
