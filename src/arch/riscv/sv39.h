#ifndef UCORE_RISCV_SV39_H
#define UCORE_RISCV_SV39_H

#include <stddef.h>
#include <stdint.h>

enum { SV39_PAGE_SIZE = 4096 };

/* In Bare mode, map the boot image and return the kernel root physical address. */
uintptr_t sv39_init(void);

/* After sv39_init, map a task slot's page-aligned code and stack alongside the kernel. */
uintptr_t sv39_init_user(size_t slot, uintptr_t code_address, uintptr_t stack_address);

/* Detach user mappings after switching away from the slot's root. */
void sv39_unmap_user(size_t slot);

/* Activate a root page table and return the verified satp value, or zero on failure. */
uint64_t sv39_enable(uintptr_t root_address);

#endif
