#include "net_socket.h"
#include "arch/riscv/timer.h"
#include "fd.h"
#include "memory.h"
#include "net/byteorder.h"
#include "net/net.h"
#include "syscall_abi.h"
#include "task.h"
#include "user_memory.h"
#include <limits.h>

/* Shared static bounce buffer keeps large datagrams off 4 KiB task kernel stacks. */
static uint8_t socket_buffer[IPV4_MAX_PAYLOAD];

static void close_socket_file(struct open_file *file)
{
    if (file->socket_proto == IPPROTO_UDP) {
        net_udp_close(file->socket_handle);
    } else if (file->socket_proto == IPPROTO_ICMP) {
        net_icmp_close(file->socket_handle);
    }
    file->socket_handle = -1;
}

static struct open_file *get_socket(long fd, long *err)
{
    struct open_file *file = fd_get(task_files(), fd);
    if (!file) {
        *err = -EBADF;
        return NULL;
    }
    if (file->kind != SOCKET) {
        *err = -ENOTSOCK;
        return NULL;
    }
    *err = 0;
    return file;
}

static long read_sockaddr_in(uintptr_t addr_ptr, unsigned int addrlen,
                             uint32_t *ip_out, uint16_t *port_out)
{
    if (!addr_ptr || addrlen < sizeof(struct user_sockaddr_in)) {
        return -EINVAL;
    }
    struct user_sockaddr_in addr;
    if (!copy_from_user(task_current_space(), &addr, addr_ptr, sizeof(addr))) {
        return -EFAULT;
    }
    if (addr.sin_family != AF_INET) {
        return -EAFNOSUPPORT;
    }
    *port_out = get_be16((const uint8_t *)&addr.sin_port);
    *ip_out = get_be32((const uint8_t *)&addr.sin_addr);
    return 0;
}

static long write_sockaddr_in(uintptr_t src_ptr, uintptr_t addrlen_ptr,
                              uint32_t ip, uint16_t port)
{
    if (!src_ptr) {
        return 0;
    }
    if (!addrlen_ptr) {
        return -EFAULT;
    }
    uint32_t user_len = 0;
    if (!copy_from_user(task_current_space(), &user_len, addrlen_ptr, sizeof(user_len))) {
        return -EFAULT;
    }
    struct user_sockaddr_in addr = {0};
    addr.sin_family = AF_INET;
    put_be16((uint8_t *)&addr.sin_port, port);
    put_be32((uint8_t *)&addr.sin_addr, ip);

    size_t copy_len = user_len < sizeof(addr) ? user_len : sizeof(addr);
    if (copy_len > 0 && !copy_to_user(task_current_space(), src_ptr, &addr, copy_len)) {
        return -EFAULT;
    }
    uint32_t actual = (uint32_t)sizeof(addr);
    if (!copy_to_user(task_current_space(), addrlen_ptr, &actual, sizeof(actual))) {
        return -EFAULT;
    }
    return 0;
}

long sys_socket(int domain, int type, int protocol)
{
    if (domain != AF_INET) {
        return -EAFNOSUPPORT;
    }
    if (type != SOCK_DGRAM) {
        return -EPROTONOSUPPORT;
    }
    if (protocol == 0) {
        protocol = IPPROTO_UDP;
    }
    if (protocol != IPPROTO_UDP && protocol != IPPROTO_ICMP) {
        return -EPROTONOSUPPORT;
    }
    if (!net_is_ready()) {
        return -ENETDOWN;
    }

    struct fd_table *files = task_files();
    int fd = fd_allocate(files, SOCKET, FD_READ | FD_WRITE);
    if (fd < 0) {
        return -EMFILE;
    }

    int handle = (protocol == IPPROTO_UDP) ? net_udp_open() : net_icmp_open();
    if (handle < 0) {
        fd_close(files, fd);
        return -EMFILE;
    }

    struct open_file *file = fd_get(files, fd);
    file->socket_proto = protocol;
    file->socket_handle = handle;
    file->rcv_timeout_ticks = 0;
    file->on_close = close_socket_file;
    return fd;
}

long sys_bind(long fd, uintptr_t addr_ptr, unsigned int addrlen)
{
    long err = 0;
    struct open_file *file = get_socket(fd, &err);
    if (!file) {
        return err;
    }
    if (file->socket_proto != IPPROTO_UDP) {
        return -EINVAL;
    }
    uint32_t ip = 0;
    uint16_t port = 0;
    err = read_sockaddr_in(addr_ptr, addrlen, &ip, &port);
    if (err) {
        return err;
    }
    int rc = net_udp_bind(file->socket_handle, ip, port);
    if (rc == -2) {
        return -EADDRINUSE;
    }
    return rc < 0 ? -EINVAL : 0;
}

long sys_sendto(long fd, uintptr_t buf_ptr, size_t len, unsigned int flags,
                uintptr_t dest_ptr, unsigned int addrlen)
{
    long err = 0;
    struct open_file *file = get_socket(fd, &err);
    if (!file) {
        return err;
    }
    if (flags & ~(unsigned int)MSG_DONTWAIT) {
        return -EINVAL;
    }
    if (!net_is_ready()) {
        return -ENETDOWN;
    }

    uint32_t dst_ip = 0;
    uint16_t dst_port = 0;
    err = read_sockaddr_in(dest_ptr, addrlen, &dst_ip, &dst_port);
    if (err) {
        return err;
    }

    if (len > LONG_MAX || (len > 0 && len - 1 > UINTPTR_MAX - buf_ptr)) {
        return -EFAULT;
    }

    if (file->socket_proto == IPPROTO_UDP) {
        if (len > UDP_MAX_PAYLOAD) {
            return -EMSGSIZE;
        }
        if (len > 0 && !copy_from_user(task_current_space(), socket_buffer, buf_ptr, len)) {
            return -EFAULT;
        }
        if (!net_udp_send(file->socket_handle, dst_ip, dst_port, socket_buffer, len, timer_now())) {
            return -EIO;
        }
        return (long)len;
    }

    if (len < ICMP_HEADER_LEN || len > ICMP_MAX_PACKET) {
        return -EMSGSIZE;
    }
    if (!copy_from_user(task_current_space(), socket_buffer, buf_ptr, len)) {
        return -EFAULT;
    }
    if (!net_icmp_send_echo(file->socket_handle, dst_ip, socket_buffer, len, timer_now())) {
        return -EIO;
    }
    return (long)len;
}

long sys_recvfrom(long fd, uintptr_t buf_ptr, size_t len, unsigned int flags,
                  uintptr_t src_ptr, uintptr_t addrlen_ptr)
{
    long err = 0;
    struct open_file *file = get_socket(fd, &err);
    if (!file) {
        return err;
    }
    if (flags & ~(unsigned int)MSG_DONTWAIT) {
        return -EINVAL;
    }
    if (len > LONG_MAX || (len > 0 && len - 1 > UINTPTR_MAX - buf_ptr)) {
        return -EFAULT;
    }

    bool nonblock = (flags & MSG_DONTWAIT) != 0;
    uint64_t now = timer_now();
    uint64_t deadline = UINT64_MAX;
    if (!nonblock && file->rcv_timeout_ticks > 0 &&
        file->rcv_timeout_ticks < UINT64_MAX - now) {
        deadline = now + file->rcv_timeout_ticks;
    }

    for (;;) {
        now = timer_now();
        if (net_is_ready()) {
            net_poll(now);
        }

        bool ready = (file->socket_proto == IPPROTO_UDP)
                         ? net_udp_has_data(file->socket_handle)
                         : net_icmp_has_data(file->socket_handle);
        if (ready) {
            size_t cap = len < sizeof(socket_buffer) ? len : sizeof(socket_buffer);
            uint32_t src_ip = 0;
            uint16_t src_port = 0;
            long n = (file->socket_proto == IPPROTO_UDP)
                         ? net_udp_recv(file->socket_handle, socket_buffer, cap, &src_ip, &src_port)
                         : net_icmp_recv(file->socket_handle, socket_buffer, cap, &src_ip);
            if (n < 0) {
                return -EIO;
            }
            if (n > 0 && !copy_to_user(task_current_space(), buf_ptr, socket_buffer, (size_t)n)) {
                return -EFAULT;
            }
            err = write_sockaddr_in(src_ptr, addrlen_ptr, src_ip, src_port);
            return err ? err : n;
        }

        if (!net_is_ready()) {
            return -ENETDOWN;
        }
        if (nonblock || now >= deadline) {
            return -EAGAIN;
        }
        task_wait_net(deadline);
    }
}

long sys_setsockopt(long fd, int level, int optname, uintptr_t optval_ptr, unsigned int optlen)
{
    long err = 0;
    struct open_file *file = get_socket(fd, &err);
    if (!file) {
        return err;
    }
    if (level != SOL_SOCKET || optname != SO_RCVTIMEO) {
        return -ENOPROTOOPT;
    }
    if (!optval_ptr || optlen < sizeof(struct user_timeval)) {
        return -EINVAL;
    }
    struct user_timeval tv;
    if (!copy_from_user(task_current_space(), &tv, optval_ptr, sizeof(tv))) {
        return -EFAULT;
    }
    if (tv.tv_sec < 0 || tv.tv_usec < 0 || tv.tv_usec >= 1000000) {
        return -EINVAL;
    }
    uint64_t frac = ((uint64_t)tv.tv_usec * QEMU_VIRT_TIMEBASE_HZ + 999999) / 1000000;
    if (frac >= UINT64_MAX || (uint64_t)tv.tv_sec > (UINT64_MAX - frac - 1) / QEMU_VIRT_TIMEBASE_HZ) {
        return -EINVAL;
    }
    file->rcv_timeout_ticks = (uint64_t)tv.tv_sec * QEMU_VIRT_TIMEBASE_HZ + frac;
    return 0;
}
