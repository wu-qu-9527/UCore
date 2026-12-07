#ifndef UCORE_RISCV_TRAP_H
#define UCORE_RISCV_TRAP_H

/* Install the direct S-mode trap entry for the boot hart. */
void trap_init(void);

/* Start an app at entry in U-mode and return its exit status. */
long user_run(void (*entry)(void));

#endif
