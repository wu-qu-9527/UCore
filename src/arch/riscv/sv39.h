#ifndef UCORE_RISCV_SV39_H
#define UCORE_RISCV_SV39_H

#include <stdint.h>

/* In Bare mode, build the kernel identity map and return the root physical address. */
uintptr_t sv39_init(void);

/* Activate the root built by sv39_init and return the verified satp value, or zero on failure. */
uint64_t sv39_enable(uintptr_t root_address);

#endif
