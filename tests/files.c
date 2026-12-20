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
    user_exit(0);
}
