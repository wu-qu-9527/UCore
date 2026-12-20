#ifndef UCORE_SYSCALL_IDS_H
#define UCORE_SYSCALL_IDS_H

/* Linux RV64。a7 为调用号，a0～a5 为参数，a0 返回结果或负 errno。 */
enum {
    USER_SYS_OPENAT = 56,
    USER_SYS_CLOSE = 57,
    USER_SYS_READ = 63,
    USER_SYS_WRITE = 64,
    USER_SYS_EXIT = 93,
    USER_SYS_EXIT_GROUP = 94,
    USER_SYS_NANOSLEEP = 101,
    USER_SYS_SCHED_YIELD = 124,
    USER_SYS_REBOOT = 142,
    USER_SYS_GETPID = 172,
    USER_SYS_BRK = 214,
    USER_SYS_CLONE = 220,
    USER_SYS_EXECVE = 221,
    USER_SYS_WAIT4 = 260,
};

/* UCore 行编辑扩展，与 Linux 的低位调用号分开。 */
#define UCORE_SYS_SKIP_LF 0x10000

#endif
