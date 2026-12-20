#include "../src/user_layout.h"
#include "../usr/syscall.h"

void user_main(void)
{
    (void)*(volatile unsigned char *)USER_STACK_GUARD;
    user_exit(1);
}
