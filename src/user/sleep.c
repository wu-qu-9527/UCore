#include "syscall.h"

__attribute__((section(".user.text"), noreturn))
void user_sleep_app(void)
{
    user_exit(user_sleep(1) == 0 ? 0 : 1);
}
