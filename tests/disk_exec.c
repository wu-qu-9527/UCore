#include "../usr/syscall.h"

void user_main(void)
{
    char c;
    long fd = user_open("text", FD_READ);
    if (fd != 3 || user_read(fd, &c, 1) != 1 || c != 'a' ||
        user_exec("missing") != -1 || user_exec("text") != -1 || user_exec("bad") != -1 ||
        user_read(fd, &c, 1) != 1 || c != 'b') {
        user_exit(1);
    }
    user_exec("check");
    user_exit(2);
}
