#include "syscall.h"

__attribute__((section(".user.text")))
static void user_puts(const char *text)
{
    for (; *text != '\0'; ++text) {
        user_putchar((unsigned char)*text);
    }
}

__attribute__((section(".user.text"), noreturn))
void user_hello_app(void)
{
    static const char greeting[] __attribute__((section(".user.rodata"))) = "Hello world\n";

    user_puts(greeting);
    user_exit(0);
}
