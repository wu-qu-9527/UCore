#ifndef UCORE_USER_SYSCALL_H
#define UCORE_USER_SYSCALL_H

/* a7 selects the call, a0 carries the argument and result. */
enum {
    USER_SYS_CONSOLE_PUTCHAR = 0,
    USER_SYS_EXIT = 1,
    USER_SYS_SLEEP = 2,
};

long user_syscall(unsigned long number, unsigned long argument);

/* Sleep for whole seconds and return zero or a negative error. */
static inline __attribute__((always_inline)) long user_sleep(unsigned long seconds)
{
    return user_syscall(USER_SYS_SLEEP, seconds);
}

#endif
