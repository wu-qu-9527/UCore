#include "arch/riscv/fdt.h"
#include "arch/riscv/sbi.h"
#include "arch/riscv/sv39.h"
#include "arch/riscv/trap.h"
#include "boot_memory.h"
#include "kprintf.h"
#include "page_pool.h"
#include "task.h"
#include "virtio_mmio.h"

enum riscv_privilege_mode {
    RISCV_PRIVILEGE_U = 0,
    RISCV_PRIVILEGE_S = 1,
    RISCV_PRIVILEGE_M = 3,
};

static void print_privilege_mode(enum riscv_privilege_mode mode)
{
    const char *name;

    switch (mode) {
    case RISCV_PRIVILEGE_M:
        name = "M-mode";
        break;
    case RISCV_PRIVILEGE_S:
        name = "S-mode";
        break;
    case RISCV_PRIVILEGE_U:
        name = "U-mode";
        break;
    default:
        name = "unknown";
        break;
    }

    kprintf("Privilege mode: %s\n", name);
}

void kernel_main(unsigned long hart_id, const void *dtb)
{
    (void)hart_id;
    /* OpenSBI hands control to this kernel in S-mode. */
    print_privilege_mode(RISCV_PRIVILEGE_S);

    /* 启动栈只有 4 KiB，设备树解析结果和可用内存表放在 .bss 中。 */
    static struct fdt_info info;
    static struct memory_map usable;
    if (!fdt_parse(dtb, &info)) {
        kprintf("Failed to parse the device tree\n");
        sbi_shutdown();
        return;
    }
    if (!boot_memory_build(&info.ram, &info.reserved, &usable)) {
        kprintf("Failed to discover usable RAM from the device tree\n");
        sbi_shutdown();
        return;
    }
    kprintf("VirtIO MMIO windows=%lu\n", (unsigned long)info.virtio_mmio.count);

    /* boot_memory_build 成功后，usable 非空，区间有序、互不重叠且页对齐，已排除零地址页。 */
    if (!page_pool_init(&usable)) {
        kprintf("Failed to initialize the physical page pool\n");
        sbi_shutdown();
        return;
    }
    kprintf("Physical page pool initialized pages=%lu\n", (unsigned long)page_pool_available());

    trap_init();
    uintptr_t root_address = sv39_init();
    if (root_address == 0) {
        kprintf("Failed to map the kernel and physical page pool\n");
        sbi_shutdown();
        return;
    }
    static struct memory_map mmio;
    if (!sv39_map_mmio(&info.virtio_mmio, &info.ram, &mmio)) {
        kprintf("Failed to map VirtIO MMIO windows\n");
        sbi_shutdown();
        return;
    }
    kprintf("Sv39 initialized root=0x%lx\n", (unsigned long)root_address);
    uint64_t satp = sv39_enable(root_address);
    if (satp == 0) {
        kprintf("Failed to enable Sv39\n");
        sbi_shutdown();
        return;
    }
    kprintf("Sv39 enabled satp=0x%lx\n", (unsigned long)satp);

    size_t disk = virtio_mmio_find_block(&mmio);
    if (disk < mmio.count) {
        kprintf("VirtIO block device pa=0x%lx va=0x%lx\n",
                (unsigned long)info.virtio_mmio.ranges[disk].start,
                (unsigned long)mmio.ranges[disk].start);
    } else {
        kprintf("VirtIO block device absent\n");
    }

    task_manager_run(root_address);
    kprintf("Shutdown.\n");
    sbi_shutdown();
}
