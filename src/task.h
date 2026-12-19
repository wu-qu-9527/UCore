#ifndef UCORE_TASK_H
#define UCORE_TASK_H

#include <stdint.h>

/* Borrow the running task's address space while handling a user trap. */
const struct address_space *task_current_space(void);

/* Run ready user tasks in round-robin order until all have exited. */
void task_manager_run(uintptr_t kernel_root);

/* Suspend the current user task in its trap handler and return when rescheduled. */
void task_yield(void);

#endif
