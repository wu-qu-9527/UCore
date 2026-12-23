#ifndef UCORE_TASK_H
#define UCORE_TASK_H

#include <stdint.h>

struct trap_frame;

/* Process calls use the current user trap frame and user virtual addresses. */
long task_fork(const struct trap_frame *frame);
long task_exec(struct trap_frame *frame, uintptr_t name);
long task_wait4(int pid, uintptr_t status, int options);

/* Borrow the running task's address space while handling a user trap. */
struct fd_table *task_files(void);
struct address_space *task_current_space(void);

/* Run ready user tasks in round-robin order until all have exited. */
void task_manager_run(uintptr_t kernel_root);

/* Only called from a running user task's trap handler. */
unsigned long task_current_pid(void);
long task_nanosleep(uintptr_t request);

/* Suspend the current user task in its trap handler and return when rescheduled. */
void task_yield(void);
void task_wait_input(void);
void task_wait_net(uint64_t deadline);

#endif
