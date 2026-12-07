#include "syscall.h"

__attribute__((noreturn))
void user_main(void)
{
    user_exit(user_sleep(1) == 0 ? 0 : 1);
}
