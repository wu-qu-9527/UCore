#include "../usr/syscall.h"

void user_main(void)
{
    char c;
    if (user_getpid() != 1 || user_read(3, &c, 1) != 1 || c != 'c') {
        user_exit(3);
    }
    user_write("disk exec ok\n", 13);
    user_exit(0);
}
