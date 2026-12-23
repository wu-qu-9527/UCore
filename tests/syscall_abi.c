#include "../src/memory.h"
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

static void check_cwd(void)
{
    char path[3] = {'?', '?', '?'};
    if (user_syscall(17, (uintptr_t)path, 1, 0) != -34 || path[0] != '?' ||
        user_syscall(17, 0, 2, 0) != -14 || user_getcwd(path, 2) != 2 ||
        path[0] != '/' || path[1] || path[2] != '?') {
        user_exit(30);
    }
}

static void check_directory(void)
{
    _Static_assert(offsetof(struct linux_dirent64, d_name) == 19, "RV64 dirent layout");
    _Alignas(8) unsigned char data[160];
    struct linux_dirent64 *entry = (void *)data;
    long fd = user_syscall(56, -100, (uintptr_t)"/", 00200000);
    long other = user_open(".", O_RDONLY);
    if (fd < 0 || other < 0 || user_syscall(61, -1, (uintptr_t)data, 24) != -9 ||
        user_syscall(61, 3, (uintptr_t)data, 24) != -20 ||
        user_open("abi", O_DIRECTORY) != -1 || user_errno != ENOTDIR ||
        user_open("..", O_WRONLY) != -1 || user_errno != EISDIR ||
        user_read(fd, data, 1) != -1 || user_errno != EISDIR) {
        user_exit(31);
    }

    /* 第一条记录装不下或复制失败时，重试仍能拿到 "."。 */
    if (user_syscall(61, fd, (uintptr_t)data, 23) != -22 ||
        user_syscall(61, fd, 0, 24) != -14 ||
        user_syscall(61, fd, (uintptr_t)data, 47) != 24 ||
        entry->d_reclen != 24 || entry->d_type != 4 || entry->d_off != 1 ||
        !entry->d_ino || memcmp(entry->d_name, ".", 2)) {
        user_exit(32);
    }
    uint64_t root = entry->d_ino;
    long pid = user_fork();
    if (!pid) {
        user_exit(user_getdents64(fd, data, 24) == 24 && entry->d_ino == root &&
                  !memcmp(entry->d_name, "..", 3) ? 33 : 34);
    }
    int status;
    if (pid < 0 || user_waitpid(pid, &status) != pid || status != (33 << 8)) {
        user_exit(35);
    }

    /* 父子共享目录位置。第一页恰好装下 abi，下一页未映射。 */
    uintptr_t base = user_brk(0);
    uintptr_t end = base + 4096;
    if (user_brk(end) != end || user_getdents64(fd, (void *)(end - 24), 64) != 24 ||
        memcmp((void *)(end - 24 + 19), "abi", 4) || user_brk(base) != base ||
        user_getdents64(fd, data, sizeof(data)) != 32 ||
        entry->d_reclen != 32 || entry->d_type != 8 || entry->d_ino == root ||
        memcmp(entry->d_name, "created", 8) || user_getdents64(fd, data, 24)) {
        user_exit(36);
    }

    /* 独立打开的 fd 从头开始，按 d_reclen 遍历，包含最长的 31 字节名称。 */
    const char *last = "1234567890123456789012345678901";
    const char *names[] = {".", "..", "abi", "created", last};
    if (user_close(user_open(last, O_CREAT)) ||
        user_getdents64(other, data, sizeof(data)) != 160) {
        user_exit(37);
    }
    size_t offset = 0;
    for (size_t i = 0; i < 5; ++i) {
        entry = (void *)(data + offset);
        if (entry->d_reclen != (i < 3 ? 24 : i == 3 ? 32 : 56) ||
            memcmp(entry->d_name, names[i], strlen(names[i]) + 1)) {
            user_exit(38);
        }
        offset += entry->d_reclen;
    }
    if (user_getdents64(other, data, sizeof(data)) || user_close(fd) || user_close(other)) {
        user_exit(39);
    }
}

static void check_sockets_absent(void)
{
    /* No NIC attached: socket() fails with -ENETDOWN, bad args return exact errnos. */
    if (user_syscall(198, 99, 2, 17) != -97 ||
        user_syscall(198, 2, 1, 6) != -93 ||
        user_syscall(198, 2, 2, 6) != -93 ||
        user_syscall(198, 2, 2, 17) != -100 ||
        user_syscall(198, 2, 2, 1) != -100 ||
        user_syscall(200, 1, 0, 0) != -88 ||
        user_syscall(208, -1, 1, 20) != -9) {
        user_exit(40);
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
    check_cwd();
    check_directory();
    check_sockets_absent();
    if (user_close(1) || user_putchar('!') != -1 || user_errno != EBADF) {
        user_exit(3);
    }
    user_syscall(93, 0x100, 0, 0);
    user_exit(4);
}
