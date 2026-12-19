#ifndef UCORE_USER_SYSCALL_H
#define UCORE_USER_SYSCALL_H

#include <stddef.h>

/* Write exactly size bytes unless interrupted by an error. Return the count or -1. */
long user_write(const void *buffer, size_t size);

/* Write one byte to the console. */
long user_putchar(unsigned char ch);

/* Terminate the user program with the requested exit status. */
void user_exit(unsigned long status) __attribute__((noreturn));

/* Sleep for whole seconds and return zero or a negative error. */
long user_sleep(unsigned long seconds);

/* Let another ready task run before resuming. */
void user_yield(void);

/* Request system shutdown. Return a negative error if firmware returns. */
long user_shutdown(void);

#endif
