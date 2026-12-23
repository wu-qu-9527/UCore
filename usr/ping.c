#include "../src/memory.h"
#include "line.h"
#include "syscall.h"

static void write_uint(unsigned long value)
{
    char digits[20];
    char *p = digits + sizeof(digits);
    do {
        *--p = (char)('0' + value % 10);
        value /= 10;
    } while (value);
    user_write_all(1, p, (size_t)(digits + sizeof(digits) - p));
}

void user_main(void)
{
    long fd = user_socket(AF_INET, SOCK_DGRAM, NET_PROTO_ICMP);
    if (fd < 0) {
        user_write_all(2, "ping: socket unavailable\n", 25);
        user_exit(1);
    }

    struct user_timeval timeout = {.tv_sec = 1, .tv_usec = 0};
    if (user_setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout)) < 0) {
        user_write_all(2, "ping: setsockopt failed\n", 24);
        user_close(fd);
        user_exit(1);
    }

    struct user_sockaddr_in dst = {
        .sin_family = AF_INET,
        .sin_port = 0,
        .sin_addr = user_ipv4(10, 0, 2, 2),
    };

    unsigned int received = 0;
    for (unsigned int seq = 1; seq <= 3; ++seq) {
        uint8_t req[16] = {8, 0, 0, 0, 0, 0, (uint8_t)(seq >> 8), (uint8_t)seq,
                           'u', 'c', 'o', 'r', 'e', '-', 'o', 'k'};
        if (user_sendto(fd, req, sizeof(req), 0, &dst, sizeof(dst)) != (long)sizeof(req)) {
            user_write_all(2, "ping: send failed\n", 18);
            continue;
        }

        uint8_t reply[64];
        struct user_sockaddr_in src = {0};
        unsigned int srclen = sizeof(src);
        long n = user_recvfrom(fd, reply, sizeof(reply), 0, &src, &srclen);
        if (n >= 16 && reply[0] == 0 && reply[1] == 0 &&
            reply[6] == req[6] && reply[7] == req[7] &&
            memcmp(reply + 8, req + 8, 8) == 0) {
            user_write_all(1, "reply seq=", 10);
            write_uint(seq);
            user_write_all(1, " bytes=", 7);
            write_uint((unsigned long)n);
            user_write_all(1, "\n", 1);
            ++received;
        } else {
            user_write_all(2, "timeout seq=", 12);
            char ch = (char)('0' + seq);
            user_write_all(2, &ch, 1);
            user_write_all(2, "\n", 1);
        }
    }

    user_close(fd);
    user_exit(received == 3 ? 0 : 1);
}
