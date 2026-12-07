#ifndef UCORE_RISCV_TIMER_H
#define UCORE_RISCV_TIMER_H

#include <stdint.h>

/* Wait for count interrupts on the boot hart. Use a nonzero interval in time-counter ticks. */
long timer_run(uint64_t interval, unsigned int count);

/* Service a supervisor timer interrupt dispatched by the trap entry. */
void timer_handle_interrupt(void);

#endif
