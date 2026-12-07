#include "syscall.h"

__attribute__((noreturn))
void user_main(void)
{
    user_shutdown();
    user_exit(1);
}
