#include "sv39.h"
#include "../../user_layout.h"

enum {
    PAGE_SHIFT = 12,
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

/* The linker keeps the boot image within one 2 MiB region. */
static _Alignas(SV39_PAGE_SIZE) uint64_t kernel_level2[TABLE_ENTRIES];
static _Alignas(SV39_PAGE_SIZE) uint64_t kernel_level1[TABLE_ENTRIES];
static _Alignas(SV39_PAGE_SIZE) uint64_t kernel_level0[TABLE_ENTRIES];
static _Alignas(SV39_PAGE_SIZE) uint64_t user_level2[USER_TASK_COUNT][TABLE_ENTRIES];
static _Alignas(SV39_PAGE_SIZE) uint64_t user_level1[USER_TASK_COUNT][TABLE_ENTRIES];
static _Alignas(SV39_PAGE_SIZE) uint64_t user_level0[USER_TASK_COUNT][TABLE_ENTRIES];

_Static_assert(USER_CODE_BASE % SV39_PAGE_SIZE == 0 && USER_CODE_SIZE % SV39_PAGE_SIZE == 0 &&
               USER_STACK_BASE % SV39_PAGE_SIZE == 0 && USER_STACK_SIZE % SV39_PAGE_SIZE == 0,
               "User mappings must be page aligned");
_Static_assert(USER_CODE_BASE + USER_CODE_SIZE <= USER_STACK_BASE &&
               (USER_CODE_BASE >> (PAGE_SHIFT + VPN_BITS)) ==
               ((USER_STACK_TOP - 1) >> (PAGE_SHIFT + VPN_BITS)),
               "User code and stack must occupy separate pages in one level-0 table");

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

    /* Only level 0 holds leaf entries, so every mapped page is 4 KiB. */
    for (uintptr_t address = start; address < end; address += SV39_PAGE_SIZE) {
        unsigned int flags = PTE_VALID | PTE_READ | PTE_ACCESSED;
        if (address < rw_start) {
            flags |= PTE_EXECUTE;
        } else {
            flags |= PTE_WRITE | PTE_DIRTY;
        }
        kernel_level0[vpn_index(address, 0)] = make_pte(address, flags);
    }

    kernel_level1[vpn_index(start, 1)] = make_pte((uintptr_t)kernel_level0, PTE_VALID);
    kernel_level2[vpn_index(start, 2)] = make_pte((uintptr_t)kernel_level1, PTE_VALID);
    return (uintptr_t)kernel_level2;
}

uintptr_t sv39_init_user(size_t slot, uintptr_t code_address, uintptr_t stack_address)
{
    const unsigned int user_flags = PTE_VALID | PTE_READ | PTE_USER | PTE_ACCESSED;
    for (uintptr_t offset = 0; offset < USER_CODE_SIZE; offset += SV39_PAGE_SIZE) {
        user_level0[slot][vpn_index(USER_CODE_BASE + offset, 0)] =
            make_pte(code_address + offset, user_flags | PTE_EXECUTE);
    }
    for (uintptr_t offset = 0; offset < USER_STACK_SIZE; offset += SV39_PAGE_SIZE) {
        user_level0[slot][vpn_index(USER_STACK_BASE + offset, 0)] =
            make_pte(stack_address + offset, user_flags | PTE_WRITE | PTE_DIRTY);
    }
    user_level1[slot][vpn_index(USER_CODE_BASE, 1)] = make_pte((uintptr_t)user_level0[slot], PTE_VALID);
    user_level2[slot][vpn_index(USER_CODE_BASE, 2)] = make_pte((uintptr_t)user_level1[slot], PTE_VALID);

    /* Share the supervisor mappings, including trap code and kernel stacks. */
    unsigned int kernel_index = vpn_index((uintptr_t)__kernel_start, 2);
    user_level2[slot][kernel_index] = kernel_level2[kernel_index];
    return (uintptr_t)user_level2[slot];
}

void sv39_unmap_user(size_t slot)
{
    user_level2[slot][vpn_index(USER_CODE_BASE, 2)] = 0;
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
