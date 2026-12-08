#ifndef UCORE_RISCV_TRAP_H
#define UCORE_RISCV_TRAP_H

#include <stdint.h>

/* Install the S-mode trap vector table for the boot hart. */
void trap_init(void);

/* Start an app in U-mode with the given entry and stack top, and return its exit status. */
long user_run(uintptr_t entry, uintptr_t stack_top);

#endif
