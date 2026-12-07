#ifndef UCORE_RISCV_TIMER_H
#define UCORE_RISCV_TIMER_H

#include <stdint.h>

enum {
    QEMU_VIRT_TIMEBASE_HZ = 10000000,
};

/* Wait for count interrupts on the boot hart. Use a nonzero interval in time-counter ticks. */
long timer_run(uint64_t interval, unsigned int count);

/* Wait for a one-shot timer on the boot hart and return zero or a negative error. */
long timer_sleep(uint64_t seconds);

/* Service a supervisor timer interrupt dispatched by the trap entry. */
void timer_handle_interrupt(void);

#endif
