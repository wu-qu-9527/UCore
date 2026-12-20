#include "../usr/syscall.h"

/* 独立使用 Linux RV64 的数值，防止用户库和内核共用错误的调用号。 */
static void check_files(void)
{
    const char *name = "abi";
    long fd = user_syscall6(56, -100, (uintptr_t)name, 0100 | 0200 | 2, 0644, 0, 0);
    if (fd != 3 || user_syscall(64, fd, (uintptr_t)"ok", 2) != 2 ||
        user_syscall(57, fd, 0, 0) || user_syscall(57, fd, 0, 0) != -9) {
        user_exit(10);
    }
    char data[2];
    fd = user_syscall(56, -100, (uintptr_t)name, 0);
    if (fd != 3 || user_syscall(64, fd, (uintptr_t)data, 1) != -9 ||
        user_syscall(63, fd, 0, 1) != -14 ||
        user_syscall(63, fd, (uintptr_t)data, 2) != 2 || data[0] != 'o' || data[1] != 'k') {
        user_exit(11);
    }
    if (user_syscall(56, -100, (uintptr_t)name, 0100 | 0200) != -17 ||
        user_syscall(56, -100, (uintptr_t)"absent", 0) != -2 ||
        user_syscall(56, -100, (uintptr_t)name, 3) != -22 ||
        user_openat(99, name, O_RDONLY, 0) != -1 || user_errno != EBADF ||
        user_close(fd) || user_open("created", O_RDONLY | O_CREAT) != 3) {
        user_exit(12);
    }
}

static void check_processes(void)
{
    /* 不支持的 clone 参数、非空参数向量和 rusage 不得被静默忽略。 */
    const char *argv[] = {"abi", NULL};
    if (user_syscall(220, 0x111, 0, 0) != -22 ||
        user_syscall(221, (uintptr_t)"abi", (uintptr_t)argv, 0) != -7 ||
        user_syscall(221, (uintptr_t)"abi", 0, 0) != -8 ||
        user_syscall6(260, -1, 0, 0, 1, 0, 0) != -22) {
        user_exit(20);
    }

    long pid = user_syscall6(220, 17, 0, 0, 0, 0, 0);
    if (pid == 0) {
        struct user_timespec delay = {0, 100000000};
        if (user_syscall(101, (uintptr_t)&delay, 0, 0)) {
            user_exit(21);
        }
        user_syscall(94, 0x12a, 0, 0);
        user_exit(22);
    }
    int status[2] = {-1, 1234};
    if (pid <= 0 || user_syscall(260, pid, (uintptr_t)status, 1) != 0 || status[0] != -1 ||
        user_syscall(260, -1, (uintptr_t)status, 0) != pid ||
        status[0] != 0x2a00 || status[1] != 1234 || user_syscall(260, pid, 0, 0) != -10) {
        user_exit(23);
    }
}

void user_main(void)
{
    for (unsigned int id = 0; id <= 5; ++id) {
        if (user_syscall(id, 0, 0, 0) != -38) {
            user_exit(1);
        }
    }
    struct user_timespec invalid = {0, 1000000000};
    if (user_syscall(101, (uintptr_t)&invalid, 0, 0) != -22 ||
        user_syscall(101, 0, 0, 0) != -14 || user_syscall(142, 0, 0, 0) != -22 ||
        user_syscall(124, 0, 0, 0) || user_syscall(172, 0, 0, 0) != 1 ||
        user_syscall(214, 0, 0, 0) <= 0) {
        user_exit(2);
    }
    check_files();
    check_processes();
    if (user_close(1) || user_putchar('!') != -1 || user_errno != EBADF) {
        user_exit(3);
    }
    user_syscall(93, 0x100, 0, 0);
    user_exit(4);
}
