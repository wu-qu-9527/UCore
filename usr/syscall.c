#include "../src/syscall_ids.h"
#include "syscall.h"


long user_fork(void)
{
    return user_syscall(USER_SYS_FORK, 0, 0, 0);
}

long user_exec(const char *name)
{
    return user_syscall(USER_SYS_EXEC, (uintptr_t)name, 0, 0);
}

long user_waitpid(long pid, long *status)
{
    return user_syscall(USER_SYS_WAITPID, pid, (uintptr_t)status, 0);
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
    return user_syscall(USER_SYS_WRITE, fd, (uintptr_t)buffer, size);
}

long user_putchar(unsigned char ch)
{
    return user_syscall(USER_SYS_CONSOLE_PUTCHAR, ch, 0, 0);
}

void user_exit(unsigned long status)
{
    user_syscall(USER_SYS_EXIT, status, 0, 0);
    for (;;) {
    }
}

long user_getpid(void)
{
    return user_syscall(USER_SYS_GETPID, 0, 0, 0);
}

long user_sleep(unsigned long seconds)
{
    return user_syscall(USER_SYS_SLEEP, seconds, 0, 0);
}

void user_yield(void)
{
    user_syscall(USER_SYS_YIELD, 0, 0, 0);
}

long user_shutdown(void)
{
    return user_syscall(USER_SYS_SHUTDOWN, 0, 0, 0);
}

long user_close(long fd)
{
    return user_syscall(USER_SYS_CLOSE, fd, 0, 0);
}

long user_open(const char *name, unsigned long flags)
{
    return user_syscall(USER_SYS_OPEN, (uintptr_t)name, flags, 0);
}

long user_read(long fd, void *buffer, size_t size)
{
    return user_syscall(USER_SYS_READ, fd, (uintptr_t)buffer, size);
}
