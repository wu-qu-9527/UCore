#ifndef UCORE_TASK_H
#define UCORE_TASK_H

#include <stdint.h>

/* Borrow the running task's address space while handling a user trap. */
struct address_space *task_current_space(void);

/* Run ready user tasks in round-robin order until all have exited. */
void task_manager_run(uintptr_t kernel_root);

/* Only called from a running user task's trap handler. */
unsigned long task_current_pid(void);
long task_sleep(uint64_t seconds);

/* Suspend the current user task in its trap handler and return when rescheduled. */
void task_yield(void);

#endif
