#ifndef UCORE_USER_SYSCALL_H
#define UCORE_USER_SYSCALL_H

#include "../src/open_flags.h"
#include "../src/syscall_abi.h"
#include <stddef.h>
#include <stdint.h>

/* 原始系统调用返回负 errno。便捷封装返回 -1，并在失败时设置 user_errno。 */
long user_syscall6(unsigned long number, unsigned long a0, unsigned long a1, unsigned long a2,
                   unsigned long a3, unsigned long a4, unsigned long a5);
static inline long user_syscall(unsigned long number, unsigned long a0, unsigned long a1, unsigned long a2)
{
    return user_syscall6(number, a0, a1, a2, 0, 0, 0);
}

extern int user_errno;
/* getcwd 返回含结尾 NUL 的长度。getdents64 返回完整记录的总字节数，目录末尾返回 0。 */
long user_getcwd(char *buffer, size_t size);
long user_getdents64(long fd, void *buffer, size_t size);
long user_openat(long dirfd, const char *name, unsigned long flags, unsigned int mode);
long user_nanosleep(const struct user_timespec *request, struct user_timespec *remaining);
long user_wait4(long pid, int *status, int options, void *usage);

long user_open(const char *name, unsigned long flags);
long user_close(long fd);
long user_read(long fd, void *buffer, size_t size);
long user_write_fd(long fd, const void *buffer, size_t size);

/* fork returns the child PID to the parent, zero to the child, or -1 on failure. */
long user_fork(void);
/* Replace this process with a named executable. Only returns on failure. */
long user_exec(const char *name);
/* Wait for a direct child. Use WIFEXITED and WEXITSTATUS to decode status. */
long user_waitpid(long pid, int *status);

/* Pass zero to query the break. A failed resize returns the unchanged break. */
uintptr_t user_brk(uintptr_t requested);

/* Write exactly size bytes unless interrupted by an error. Return the count or -1. */
long user_write(const void *buffer, size_t size);

/* Write one byte to the console. */
long user_putchar(unsigned char ch);

/* Terminate the user program with the requested exit status. */
void user_exit(unsigned long status) __attribute__((noreturn));

/* Return the current task ID. */
long user_getpid(void);

/* Sleep for whole seconds and return zero or a negative error. */
long user_sleep(unsigned long seconds);

/* Let another ready task run before resuming. */
void user_yield(void);

/* Request system shutdown. Return a negative error if firmware returns. */
long user_shutdown(void);

/* Network byte-order helpers for sockaddr_in (RV64 is little-endian). */
static inline uint16_t user_htons(uint16_t value)
{
    return (uint16_t)((value >> 8) | (value << 8));
}

static inline uint16_t user_ntohs(uint16_t value)
{
    return user_htons(value);
}

static inline uint32_t user_htonl(uint32_t value)
{
    return ((value & 0x000000ffu) << 24) |
           ((value & 0x0000ff00u) << 8) |
           ((value & 0x00ff0000u) >> 8) |
           ((value & 0xff000000u) >> 24);
}

static inline uint32_t user_ntohl(uint32_t value)
{
    return user_htonl(value);
}

static inline uint32_t user_ipv4(uint8_t a, uint8_t b, uint8_t c, uint8_t d)
{
    return (uint32_t)a | ((uint32_t)b << 8) | ((uint32_t)c << 16) | ((uint32_t)d << 24);
}

long user_socket(int domain, int type, int protocol);
long user_bind(long fd, const struct user_sockaddr_in *addr, unsigned int addrlen);
long user_sendto(long fd, const void *buffer, size_t length, unsigned int flags,
                 const struct user_sockaddr_in *dest, unsigned int addrlen);
long user_recvfrom(long fd, void *buffer, size_t length, unsigned int flags,
                   struct user_sockaddr_in *src, unsigned int *addrlen);
long user_setsockopt(long fd, int level, int optname, const void *optval, unsigned int optlen);

#endif
