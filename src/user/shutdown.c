#include "syscall.h"

__attribute__((section(".user.text"), noreturn))
void user_shutdown_app(void)
{
    user_shutdown();
    user_exit(1);
}
