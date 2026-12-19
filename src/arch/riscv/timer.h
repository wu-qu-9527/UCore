#ifndef UCORE_RISCV_TIMER_H
#define UCORE_RISCV_TIMER_H

#include <stdbool.h>
#include <stdint.h>

enum {
    QEMU_VIRT_TIMEBASE_HZ = 10000000,
};

uint64_t timer_now(void);

/* End the slice after 10 ms or at the first wakeup, whichever comes first. */
long timer_start_slice(uint64_t wakeup);
bool timer_slice_expired(void);
void timer_stop_slice(void);

/* Idle the boot hart until an absolute time-counter deadline. */
long timer_wait_until(uint64_t deadline);

/* Service a supervisor timer interrupt dispatched by the trap entry. */
void timer_handle_interrupt(void);

#endif
