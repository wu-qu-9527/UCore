#include "syscall.h"

void user_main(void)
{
    user_write("Hello from UCFS!\n", 17);
    user_exit(0);
}
