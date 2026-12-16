#include "sv39.h"

enum {
    SATP_MODE_SHIFT = 60,
    SATP_MODE_SV39 = 8,
};

/*
 * 修改内存中的 PTE 后，处理器仍可能使用缓存的旧地址转换。
 * sfence.vma 的两个 x0 表示覆盖所有虚拟地址和所有地址空间标识符（ASID）。
 * 指令只同步当前 hart；"memory" 告诉编译器不能把内存访问移过这段汇编。
 */
void sv39_flush(void)
{
    asm volatile("sfence.vma x0, x0" ::: "memory");
}

uint64_t sv39_enable(uintptr_t root_address)
{
    /*
     * RV64 的 satp 分为 MODE[63:60]、ASID[59:44] 和根页表 PPN[43:0]。
     * MODE=8 选择 Sv39。根页表按 4 KiB 对齐，去掉低 12 位就得到物理页号。
     * 所有任务暂时共用 ASID 0，所以切换根页表时还需清除旧的地址转换。
     */
    const uint64_t satp = ((uint64_t)SATP_MODE_SV39 << SATP_MODE_SHIFT) |
                          ((uint64_t)root_address >> SV39_PAGE_SHIFT);
    uint64_t active_satp;

    /*
     * 切换前先同步新页表的写入，再由 csrw 装入新的根页表。
     * 写 satp 本身不会清除旧转换，因此切换后再次执行 sfence.vma。
     * 最后用 csrr 读回 satp，检查硬件是否接受了请求的模式和根页号。
     */
    asm volatile("sfence.vma x0, x0\n\t"
                 "csrw satp, %1\n\t"
                 "sfence.vma x0, x0\n\t"
                 "csrr %0, satp\n"
                 : "=r"(active_satp) : "r"(satp) : "memory");
    return active_satp == satp ? active_satp : 0;
}
