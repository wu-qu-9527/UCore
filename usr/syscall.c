#include "../src/syscall_ids.h"
#include "syscall.h"

int user_errno;

static long result(long value)
{
    if (value < 0) {
        user_errno = (int)-value;
        return -1;
    }
    return value;
}

long user_fork(void)
{
    return result(user_syscall(USER_SYS_CLONE, SIGCHLD, 0, 0));
}

long user_exec(const char *name)
{
    return result(user_syscall(USER_SYS_EXECVE, (uintptr_t)name, 0, 0));
}

long user_wait4(long pid, int *status, int options, void *usage)
{
    return result(user_syscall6(USER_SYS_WAIT4, pid, (uintptr_t)status, options, (uintptr_t)usage, 0, 0));
}

long user_waitpid(long pid, int *status)
{
    return user_wait4(pid, status, 0, NULL);
}

uintptr_t user_brk(uintptr_t requested)
{
    return (uintptr_t)user_syscall(USER_SYS_BRK, requested, 0, 0);
}

long user_write(const void *buffer, size_t size)
{
    return user_write_fd(1, buffer, size);
}

long user_write_fd(long fd, const void *buffer, size_t size)
{
    return result(user_syscall(USER_SYS_WRITE, fd, (uintptr_t)buffer, size));
}

long user_putchar(unsigned char ch)
{
    return user_write(&ch, 1) == 1 ? 0 : -1;
}

void user_exit(unsigned long status)
{
    user_syscall(USER_SYS_EXIT, status, 0, 0);
    for (;;) {
    }
}

long user_getpid(void)
{
    return result(user_syscall(USER_SYS_GETPID, 0, 0, 0));
}

long user_nanosleep(const struct user_timespec *request, struct user_timespec *remaining)
{
    return result(user_syscall(USER_SYS_NANOSLEEP, (uintptr_t)request, (uintptr_t)remaining, 0));
}

long user_sleep(unsigned long seconds)
{
    if (seconds > INT64_MAX) {
        return result(-EINVAL);
    }
    struct user_timespec request = {.tv_sec = seconds};
    return user_nanosleep(&request, NULL);
}

void user_yield(void)
{
    user_syscall(USER_SYS_SCHED_YIELD, 0, 0, 0);
}

long user_shutdown(void)
{
    return result(user_syscall(USER_SYS_REBOOT, LINUX_REBOOT_MAGIC1, LINUX_REBOOT_MAGIC2,
                               LINUX_REBOOT_CMD_POWER_OFF));
}

long user_close(long fd)
{
    return result(user_syscall(USER_SYS_CLOSE, fd, 0, 0));
}

long user_getcwd(char *buffer, size_t size)
{
    return result(user_syscall(USER_SYS_GETCWD, (uintptr_t)buffer, size, 0));
}

long user_getdents64(long fd, void *buffer, size_t size)
{
    return result(user_syscall(USER_SYS_GETDENTS64, fd, (uintptr_t)buffer, size));
}

long user_openat(long dirfd, const char *name, unsigned long flags, unsigned int mode)
{
    return result(user_syscall6(USER_SYS_OPENAT, dirfd, (uintptr_t)name, flags, mode, 0, 0));
}

long user_open(const char *name, unsigned long flags)
{
    return user_openat(AT_FDCWD, name, flags, 0666);
}

long user_read(long fd, void *buffer, size_t size)
{
    return result(user_syscall(USER_SYS_READ, fd, (uintptr_t)buffer, size));
}

long user_socket(int domain, int type, int protocol)
{
    return result(user_syscall(USER_SYS_SOCKET, (unsigned long)domain,
                               (unsigned long)type, (unsigned long)protocol));
}

long user_bind(long fd, const struct user_sockaddr_in *addr, unsigned int addrlen)
{
    return result(user_syscall(USER_SYS_BIND, (unsigned long)fd, (uintptr_t)addr, addrlen));
}

long user_sendto(long fd, const void *buffer, size_t length, unsigned int flags,
                 const struct user_sockaddr_in *dest, unsigned int addrlen)
{
    return result(user_syscall6(USER_SYS_SENDTO, (unsigned long)fd, (uintptr_t)buffer,
                                length, flags, (uintptr_t)dest, addrlen));
}

long user_recvfrom(long fd, void *buffer, size_t length, unsigned int flags,
                   struct user_sockaddr_in *src, unsigned int *addrlen)
{
    return result(user_syscall6(USER_SYS_RECVFROM, (unsigned long)fd, (uintptr_t)buffer,
                                length, flags, (uintptr_t)src, (uintptr_t)addrlen));
}

long user_setsockopt(long fd, int level, int optname, const void *optval, unsigned int optlen)
{
    return result(user_syscall6(USER_SYS_SETSOCKOPT, (unsigned long)fd, (unsigned long)level,
                                (unsigned long)optname, (uintptr_t)optval, optlen, 0));
}
