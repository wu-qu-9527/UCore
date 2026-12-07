#include "syscall.h"

__attribute__((section(".user.text"), noreturn))
void user_main(void)
{
    static const char greeting[] __attribute__((section(".user.rodata"))) = "Hello, I'm ug!\n";
    for (const char *next = greeting; *next != '\0'; ++next) {
        user_syscall(USER_SYS_CONSOLE_PUTCHAR, (unsigned char)*next);
    }
    user_syscall(USER_SYS_EXIT, 0);
    for (;;) {
    }
}
