#include "arch/riscv/fdt.h"
#include "arch/riscv/sbi.h"
#include "arch/riscv/sv39.h"
#include "arch/riscv/trap.h"
#include "kprintf.h"
#include "task.h"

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

static bool print_ram_region(uint64_t base, uint64_t size, void *context)
{
    (void)context;
    unsigned long end = base + size;
    kprintf("RAM region base=0x%lx end=0x%lx size=0x%lx\n", (unsigned long)base, (unsigned long)end, (unsigned long)size);
    return true;
}

static bool ignore_reservation(uint64_t base, uint64_t size, void *context)
{
    (void)base;
    (void)size;
    (void)context;
    return true;
}

void kernel_main(unsigned long hart_id, const void *dtb)
{
    (void)hart_id;
    /* OpenSBI hands control to this kernel in S-mode. */
    print_privilege_mode(RISCV_PRIVILEGE_S);

    uint64_t ram_bytes;
    if (fdt_scan_memory(dtb, print_ram_region, ignore_reservation, NULL, &ram_bytes)) {
        kprintf("RAM total %lu MiB (%lu bytes)\n",
                (unsigned long)(ram_bytes / (1024 * 1024)), (unsigned long)ram_bytes);
    } else {
        kprintf("Failed to discover RAM from the device tree\n");
    }

    trap_init();
    uintptr_t root_address = sv39_init();
    kprintf("Sv39 initialized root=0x%lx\n", (unsigned long)root_address);
    uint64_t satp = sv39_enable(root_address);
    if (satp == 0) {
        kprintf("Failed to enable Sv39\n");
        sbi_shutdown();
        return;
    }
    kprintf("Sv39 enabled satp=0x%lx\n", (unsigned long)satp);

    task_manager_run(root_address);
    kprintf("Shutdown.\n");
    sbi_shutdown();
}
