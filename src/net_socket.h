#ifndef UCORE_NET_SOCKET_H
#define UCORE_NET_SOCKET_H

#include <stddef.h>
#include <stdint.h>

long sys_socket(int domain, int type, int protocol);
long sys_bind(long fd, uintptr_t addr_ptr, unsigned int addrlen);
long sys_sendto(long fd, uintptr_t buf_ptr, size_t len, unsigned int flags,
                uintptr_t dest_ptr, unsigned int addrlen);
long sys_recvfrom(long fd, uintptr_t buf_ptr, size_t len, unsigned int flags,
                  uintptr_t src_ptr, uintptr_t addrlen_ptr);
long sys_setsockopt(long fd, int level, int optname, uintptr_t optval_ptr, unsigned int optlen);

#endif
