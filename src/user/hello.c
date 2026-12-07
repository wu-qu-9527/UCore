#include "syscall.h"

__attribute__((section(".user.text")))
static void user_puts(const char *text)
{
    for (; *text != '\0'; ++text) {
        user_syscall(USER_SYS_CONSOLE_PUTCHAR, (unsigned char)*text);
    }
}

__attribute__((section(".user.text"), noreturn))
void user_main(void)
{
    static const char greeting[] __attribute__((section(".user.rodata"))) = "Hello, I'm ug!\n";
    static const char awake[] __attribute__((section(".user.rodata"))) = "Woke up in U-mode.\n";

    user_puts(greeting);
    long status = user_sleep(1);
    if (status == 0) {
        user_puts(awake);
    }
    user_syscall(USER_SYS_EXIT, status == 0 ? 0 : 1);
    for (;;) {
    }
}
