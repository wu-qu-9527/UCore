#ifndef UCORE_SYSCALL_ABI_H
#define UCORE_SYSCALL_ABI_H

#include <stdint.h>

/* Linux RISC-V UAPI 子集。仅包含当前内核实际处理的参数和错误。 */
struct user_timespec {
    int64_t tv_sec;
    int64_t tv_nsec;
};

enum {
    SIGILL = 4,
    SIGTRAP = 5,
    SIGSEGV = 11,
    SIGCHLD = 17,
    WNOHANG = 1,
};

#define WIFEXITED(status) (((status) & 0x7f) == 0)
#define WEXITSTATUS(status) (((status) >> 8) & 0xff)
#define WTERMSIG(status) ((status) & 0x7f)
#define WIFSIGNALED(status) ((unsigned int)(WTERMSIG(status) - 1) < 126)

#define LINUX_REBOOT_MAGIC1 0xfee1deadu
#define LINUX_REBOOT_MAGIC2 672274793u
#define LINUX_REBOOT_CMD_POWER_OFF 0x4321fedcu

enum {
    ENOENT = 2,
    EIO = 5,
    E2BIG = 7,
    ENOEXEC = 8,
    EBADF = 9,
    ECHILD = 10,
    EAGAIN = 11,
    ENOMEM = 12,
    EFAULT = 14,
    EEXIST = 17,
    EINVAL = 22,
    EMFILE = 24,
    EFBIG = 27,
    ENOSPC = 28,
    EROFS = 30,
    ENAMETOOLONG = 36,
    ENOSYS = 38,
};

#endif
