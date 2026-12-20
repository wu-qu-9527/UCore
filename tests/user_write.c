#include "../src/user_layout.h"
#include "../usr/syscall.h"

#include <stdint.h>

enum { PAGE = 4096 };
static _Alignas(PAGE) unsigned char pages[2 * PAGE];

void user_main(void)
{
    if (user_syscall6(0x7fff, 0x123456789abcdef0UL, 0x8000000000000001UL, 0xfedcba9876543210UL,
                      0xa300000000000003UL, 0xa400000000000004UL, 0xa500000000000005UL) != 1 ||
        user_syscall(0x7ffe, 0, 0, 0) != -ENOSYS) {
        user_exit(10);
    }
    if (user_write(NULL, 0) != 0 || user_write(NULL, 1) != -1 ||
        user_write((void *)USER_STACK_GUARD, 1) != -1 ||
        user_write((void *)0x80200000, 1) != -1 ||
        user_write((void *)UINTPTR_MAX, 2) != -1 ||
        user_write(pages, SIZE_MAX) != -1) {
        user_exit(1);
    }

    /* Cross a page boundary, then a kernel buffer boundary. Include a NUL byte. */
    unsigned char *start = pages + PAGE - 2;
    start[0] = 'W';
    start[1] = 0;
    for (size_t i = 2; i < 132; ++i) {
        start[i] = 'x';
    }
    start[132] = '\n';
    if (user_write(start, 133) != 133) {
        user_exit(2);
    }

    /* The page after this final BSS page is unmapped. */
    pages[sizeof(pages) - 2] = 'P';
    pages[sizeof(pages) - 1] = '\n';
    if (user_write(pages + sizeof(pages) - 2, 4) != 2 ||
        user_write("ok\n", 3) != 3) {
        user_exit(3);
    }
    if (user_write_fd(0, NULL, 0) != -1 || user_write_fd(2, "err\n", 4) != 4) {
        user_exit(12);
    }
    if (user_close(-1) != -1 || user_close(2) || user_close(2) != -1 || user_write_fd(2, NULL, 0) != -1) {
        user_exit(11);
    }
    user_exit(0);
}
