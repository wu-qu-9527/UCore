#ifndef UCORE_SYSCALL_IDS_H
#define UCORE_SYSCALL_IDS_H

/* a7 selects the call, a0 carries the argument and result. */
enum {
    USER_SYS_CONSOLE_PUTCHAR = 0,
    USER_SYS_EXIT = 1,
    USER_SYS_SLEEP = 2,
    USER_SYS_SHUTDOWN = 3,
    USER_SYS_YIELD = 4,
};

#endif
