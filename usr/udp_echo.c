#include "../src/memory.h"
#include "line.h"
#include "syscall.h"

void user_main(void)
{
    long fd = user_socket(AF_INET, SOCK_DGRAM, NET_PROTO_UDP);
    if (fd < 0) {
        user_write_all(2, "udp_echo: socket unavailable\n", 29);
        user_exit(1);
    }

    struct user_sockaddr_in local = {
        .sin_family = AF_INET,
        .sin_port = user_htons(5000),
        .sin_addr = 0,
    };
    if (user_bind(fd, &local, sizeof(local)) < 0) {
        user_write_all(2, "udp_echo: bind failed\n", 22);
        user_close(fd);
        user_exit(1);
    }

    struct user_timeval timeout = {.tv_sec = 2, .tv_usec = 0};
    if (user_setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout)) < 0) {
        user_write_all(2, "udp_echo: setsockopt failed\n", 28);
        user_close(fd);
        user_exit(1);
    }

    struct user_sockaddr_in dst = {
        .sin_family = AF_INET,
        .sin_port = user_htons(5000),
        .sin_addr = user_ipv4(10, 0, 2, 2),
    };
    static const char message[] = "ucore-udp-ping";
    if (user_sendto(fd, message, sizeof(message) - 1, 0, &dst, sizeof(dst)) != (long)(sizeof(message) - 1)) {
        user_write_all(2, "udp_echo: send failed\n", 22);
        user_close(fd);
        user_exit(1);
    }

    char reply[128];
    struct user_sockaddr_in src = {0};
    unsigned int srclen = sizeof(src);
    long n = user_recvfrom(fd, reply, sizeof(reply), 0, &src, &srclen);
    if (n < 0) {
        user_write_all(2, "udp_echo: timeout\n", 18);
        user_close(fd);
        user_exit(1);
    }

    user_write_all(1, "udp reply: ", 11);
    if (n > 0) {
        user_write_all(1, reply, (size_t)n);
    }
    user_write_all(1, "\n", 1);
    user_close(fd);
    user_exit(0);
}
