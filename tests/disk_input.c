#include "../usr/syscall.h"

void user_main(void)
{
    char c;
    user_write("child input> ", 13);
    if (user_read(0, &c, 1) != 1 || c != 'z') {
        user_exit(1);
    }
    user_write("child received z\n", 17);
    user_exit(0);
}
