#ifndef UCORE_RISCV_TRAP_H
#define UCORE_RISCV_TRAP_H

#include <stdint.h>

/* Install the S-mode trap vector table for the boot hart. */
void trap_init(void);

struct trap_frame;

/* Start at entry with a fresh stack, or resume the supplied fork frame. */
long user_run(uintptr_t entry, uintptr_t stack_top, const struct trap_frame *resume);

#endif
