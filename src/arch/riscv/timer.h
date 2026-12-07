#ifndef UCORE_RISCV_TIMER_H
#define UCORE_RISCV_TIMER_H

#include <stdbool.h>
#include <stdint.h>

enum {
    QEMU_VIRT_TIMEBASE_HZ = 10000000,
};

/* Manage the running user task's 10 ms time slice. */
long timer_start_slice(void);
long timer_resume_slice(void);
bool timer_slice_expired(void);
void timer_stop_slice(void);

/* Wait for count interrupts on the boot hart. Use a nonzero interval in time-counter ticks. */
long timer_run(uint64_t interval, unsigned int count);

/* Wait for a one-shot timer on the boot hart and return zero or a negative error. */
long timer_sleep(uint64_t seconds);

/* Service a supervisor timer interrupt dispatched by the trap entry. */
void timer_handle_interrupt(void);

#endif
