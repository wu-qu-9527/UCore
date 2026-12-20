#ifndef UCORE_SYSCALL_IDS_H
#define UCORE_SYSCALL_IDS_H

/* a7 selects the call, a0..a2 carry arguments and a0 returns the result. */
enum {
    USER_SYS_CONSOLE_PUTCHAR = 0,
    USER_SYS_EXIT = 1,
    USER_SYS_SLEEP = 2,
    USER_SYS_SHUTDOWN = 3,
    USER_SYS_YIELD = 4,
    USER_SYS_SKIP_LF = 5,
    USER_SYS_OPEN = 56,
    USER_SYS_CLOSE = 57,
    USER_SYS_READ = 63,
    USER_SYS_WRITE = 64,
    USER_SYS_GETPID = 172,
    USER_SYS_BRK = 214,
    USER_SYS_FORK = 220,
    USER_SYS_EXEC = 221,
    USER_SYS_WAITPID = 260,
};

#endif
