#ifndef UCORE_SYSCALL_ABI_H
#define UCORE_SYSCALL_ABI_H

#include <stdint.h>

/* Linux RISC-V UAPI 子集。仅包含当前内核实际处理的参数和错误。 */
struct user_timespec {
    int64_t tv_sec;
    int64_t tv_nsec;
};

enum { DT_DIR = 4, DT_REG = 8 };

/* 按 d_reclen 前进到下一条记录。d_off 是目录续读位置，不是缓冲区偏移。 */
struct linux_dirent64 {
    uint64_t d_ino;
    int64_t d_off;
    uint16_t d_reclen;
    uint8_t d_type;
    char d_name[];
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
    ENOTDIR = 20,
    EISDIR = 21,
    EINVAL = 22,
    EMFILE = 24,
    EFBIG = 27,
    ENOSPC = 28,
    EROFS = 30,
    ERANGE = 34,
    ENAMETOOLONG = 36,
    ENOSYS = 38,
};

#endif
