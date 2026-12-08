#include "../src/user_layout.h"
#include "syscall.h"

__attribute__((noreturn))
void user_main(void)
{
    /* Both apps check a private byte at the same virtual stack address. */
    volatile unsigned char *const stack_marker = (volatile unsigned char *)USER_STACK_BASE;
    *stack_marker = 'A';
    for (unsigned int i = 0; i < 10000; ++i) {
        user_putchar('A');
        if (*stack_marker != 'A') {
            user_exit(1);
        }
    }
    user_exit(0);
}
