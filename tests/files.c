#include "../usr/syscall.h"

void user_main(void)
{
    if (user_open("file", FD_READ) != -1 || user_open("", FD_WRITE | FD_CREATE) != -1 ||
        user_open("file", FD_CREATE) != -1 || user_open("file", 0x100000001UL) != -1) {
        user_exit(1);
    }
    long fd = user_open("file", FD_READ | FD_WRITE | FD_CREATE);
    if (fd != 3) {
        user_exit(2);
    }
    for (int i = 4; i < 16; ++i) {
        if (user_open("file", FD_READ) != i) {
            user_exit(3);
        }
    }
    if (user_open("absent", FD_CREATE | FD_WRITE) != -1 || user_close(5) ||
        user_open("absent", FD_READ) != -1 || user_open("file", FD_READ) != 5) {
        user_exit(4);
    }
    for (int i = 4; i < 16; ++i) {
        user_close(i);
    }
    static _Alignas(4096) unsigned char data[8192];
    long sample = user_open("sample", FD_READ);
    if (user_read(fd, data, 1) != 0 || sample != 4 ||
        user_read(sample, (void *)"readonly", 1) != -1 ||
        user_read(sample, data, sizeof(data)) != 4100 || user_read(sample, data, 1)) {
        user_exit(5);
    }
    for (size_t i = 0; i < 4100; ++i) {
        if (data[i] != (unsigned char)i) {
            user_exit(6);
        }
    }
    user_close(sample);
    sample = user_open("sample", FD_READ);
    if (user_read(sample, data + sizeof(data) - 1, 2) != 1 ||
        user_read(sample, data, 1) != 1 || data[0] != 1) {
        user_exit(7);
    }
    user_exit(0);
}
