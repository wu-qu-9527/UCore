#ifndef UCORE_USER_SYSCALL_H
#define UCORE_USER_SYSCALL_H

#include <stddef.h>
#include <stdint.h>

long user_syscall(unsigned long number, unsigned long arg0, unsigned long arg1, unsigned long arg2);

#include "../src/open_flags.h"
long user_open(const char *name, unsigned long flags);
long user_close(long fd);
long user_read(long fd, void *buffer, size_t size);
long user_write_fd(long fd, const void *buffer, size_t size);

/* fork returns the child PID to the parent, zero to the child, or -1 on failure. */
long user_fork(void);
/* Replace this process with a named embedded app. Only returns on failure. */
long user_exec(const char *name);
/* Wait for a direct child. Optionally store its raw exit status. */
long user_waitpid(long pid, long *status);

/* Pass zero to query the break. A failed resize returns the unchanged break. */
uintptr_t user_brk(uintptr_t requested);

/* Write exactly size bytes unless interrupted by an error. Return the count or -1. */
long user_write(const void *buffer, size_t size);

/* Write one byte to the console. */
long user_putchar(unsigned char ch);

/* Terminate the user program with the requested exit status. */
void user_exit(unsigned long status) __attribute__((noreturn));

/* Return the current task ID. */
long user_getpid(void);

/* Sleep for whole seconds and return zero or a negative error. */
long user_sleep(unsigned long seconds);

/* Let another ready task run before resuming. */
void user_yield(void);

/* Request system shutdown. Return a negative error if firmware returns. */
long user_shutdown(void);

#endif
