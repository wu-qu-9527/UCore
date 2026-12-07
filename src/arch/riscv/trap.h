#ifndef UCORE_RISCV_TRAP_H
#define UCORE_RISCV_TRAP_H

/* Install the direct S-mode trap entry for the boot hart. */
void trap_init(void);

#endif
