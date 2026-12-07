#include "syscall.h"

__attribute__((noreturn))
void user_main(void)
{
    for (unsigned int i = 0; i < 10000; ++i) {
        user_putchar('B');
    }
    user_exit(0);
}
