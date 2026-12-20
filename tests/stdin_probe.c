#include "../usr/syscall.h"

void user_main(void)
{
    unsigned char c;
    user_write("stdin ready\n", 12);
    user_sleep(1);
    if (user_read(0, NULL, 0) || user_read(0, NULL, 1) != -1 ||
        user_read(0, &c, 1) != 1 || c != 'a' ||
        user_read(0, &c, 1) != 1 || c != 'b') {
        user_exit(1);
    }
    user_exit(0);
}
