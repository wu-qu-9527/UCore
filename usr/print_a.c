#include "../src/user_layout.h"
#include "syscall.h"

static const unsigned char symbol[] = "A";
static volatile unsigned int remaining = 10000;
static volatile unsigned char marker;

__attribute__((noreturn))
void user_main(void)
{
    /* Both apps check a private byte at the same virtual stack address. */
    volatile unsigned char *const stack_marker = (volatile unsigned char *)USER_STACK_BASE;
    if (remaining != 10000 || marker != 0) {
        user_exit(2);
    }
    /* 通过 volatile 读取，确保实际访问只读数据页。 */
    unsigned char ch = *(const volatile unsigned char *)symbol;
    marker = ch;
    *stack_marker = ch;
    while (remaining != 0) {
        user_putchar(ch);
        --remaining;
        if (*stack_marker != ch || marker != ch) {
            user_exit(1);
        }
    }
    user_exit(0);
}
