#ifndef UCORE_USER_SYSCALL_H
#define UCORE_USER_SYSCALL_H

/* a7 selects the call, a0 carries the argument and result. */
enum {
    USER_SYS_CONSOLE_PUTCHAR = 0,
    USER_SYS_EXIT = 1,
};

long user_syscall(unsigned long number, unsigned long argument);

#endif
