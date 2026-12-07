#ifndef UCORE_RISCV_TRAP_H
#define UCORE_RISCV_TRAP_H

/* Install the direct S-mode trap entry for the boot hart. */
void trap_init(void);

/* Start the built-in program in U-mode and return its exit status. */
long user_run(void);

#endif
