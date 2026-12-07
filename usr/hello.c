#include "syscall.h"

static void user_puts(const char *text)
{
    for (; *text != '\0'; ++text) {
        user_putchar((unsigned char)*text);
    }
}

__attribute__((noreturn))
void user_main(void)
{
    static const char greeting[] = "Hello world\n";

    user_puts(greeting);
    user_exit(0);
}
