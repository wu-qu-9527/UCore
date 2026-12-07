#include "../syscall_ids.h"
#include "syscall.h"

long user_syscall(unsigned long number, unsigned long argument);

__attribute__((section(".user.text")))
long user_putchar(unsigned char ch)
{
    return user_syscall(USER_SYS_CONSOLE_PUTCHAR, ch);
}

__attribute__((section(".user.text")))
void user_exit(unsigned long status)
{
    user_syscall(USER_SYS_EXIT, status);
    for (;;) {
    }
}

__attribute__((section(".user.text")))
long user_sleep(unsigned long seconds)
{
    return user_syscall(USER_SYS_SLEEP, seconds);
}

__attribute__((section(".user.text")))
long user_shutdown(void)
{
    return user_syscall(USER_SYS_SHUTDOWN, 0);
}
