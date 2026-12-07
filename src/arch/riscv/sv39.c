#include "sv39.h"

enum {
    PAGE_SHIFT = 12,
    PAGE_SIZE = 1 << PAGE_SHIFT,
    VPN_BITS = 9,
    TABLE_ENTRIES = 1 << VPN_BITS,
    PTE_PPN_SHIFT = 10,
    PTE_VALID = 1 << 0,
    PTE_READ = 1 << 1,
    PTE_WRITE = 1 << 2,
    PTE_EXECUTE = 1 << 3,
    PTE_USER = 1 << 4,
    PTE_ACCESSED = 1 << 6,
    PTE_DIRTY = 1 << 7,
    SATP_MODE_SHIFT = 60,
    SATP_MODE_SV39 = 8,
};

extern const char __kernel_start[];
extern const char __kernel_rw_start[];
extern const char __kernel_end[];
extern const char __user_text_start[];
extern const char __user_text_end[];
extern const char __user_stack_start[];
extern const char __user_stack_top[];

/* The linker keeps the boot image within one 2 MiB region. */
static _Alignas(PAGE_SIZE) uint64_t level2[TABLE_ENTRIES];
static _Alignas(PAGE_SIZE) uint64_t level1[TABLE_ENTRIES];
static _Alignas(PAGE_SIZE) uint64_t level0[TABLE_ENTRIES];

static unsigned int vpn_index(uintptr_t address, unsigned int level)
{
    return (address >> (PAGE_SHIFT + level * VPN_BITS)) & (TABLE_ENTRIES - 1);
}

static uint64_t make_pte(uintptr_t physical_address, unsigned int flags)
{
    return ((uint64_t)(physical_address >> PAGE_SHIFT) << PTE_PPN_SHIFT) | flags;
}

uintptr_t sv39_init(void)
{
    const uintptr_t start = (uintptr_t)__kernel_start;
    const uintptr_t rw_start = (uintptr_t)__kernel_rw_start;
    const uintptr_t end = (uintptr_t)__kernel_end;
    const uintptr_t user_text_start = (uintptr_t)__user_text_start;
    const uintptr_t user_text_end = (uintptr_t)__user_text_end;
    const uintptr_t user_stack_start = (uintptr_t)__user_stack_start;
    const uintptr_t user_stack_top = (uintptr_t)__user_stack_top;

    /* Only level 0 holds leaf entries, so every mapped page is 4 KiB. */
    for (uintptr_t address = start; address < end; address += PAGE_SIZE) {
        unsigned int flags = PTE_VALID | PTE_READ | PTE_ACCESSED;
        if (address < rw_start) {
            flags |= PTE_EXECUTE;
        } else {
            flags |= PTE_WRITE | PTE_DIRTY;
        }
        if ((address >= user_text_start && address < user_text_end) ||
            (address >= user_stack_start && address < user_stack_top)) {
            flags |= PTE_USER;
        }
        level0[vpn_index(address, 0)] = make_pte(address, flags);
    }

    level1[vpn_index(start, 1)] = make_pte((uintptr_t)level0, PTE_VALID);
    level2[vpn_index(start, 2)] = make_pte((uintptr_t)level1, PTE_VALID);
    return (uintptr_t)level2;
}

uint64_t sv39_enable(uintptr_t root_address)
{
    const uint64_t satp = ((uint64_t)SATP_MODE_SV39 << SATP_MODE_SHIFT) |
                          ((uint64_t)root_address >> PAGE_SHIFT);
    uint64_t active_satp;

    /*
     * The first sfence.vma orders the page-table stores before later page walks.
     * csrw installs the Sv39 mode, ASID, and root page number in satp.
     * The second sfence.vma invalidates cached translations on this hart after the switch.
     * csrr reads back satp to verify that the requested value took effect.
     */
    asm volatile("sfence.vma x0, x0\n\t"
                 "csrw satp, %1\n\t"
                 "sfence.vma x0, x0\n\t"
                 "csrr %0, satp\n"
                 : "=r"(active_satp) : "r"(satp) : "memory");
    return active_satp == satp ? active_satp : 0;
}
