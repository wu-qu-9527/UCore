#include "../usr/syscall.h"

void user_main(void)
{
    char c;
    long fd = user_open("text", O_RDONLY);
    if (fd != 3 || user_read(fd, &c, 1) != 1 || c != 'a' ||
        user_exec("missing") != -1 || user_exec("text") != -1 || user_exec("bad") != -1 ||
        user_read(fd, &c, 1) != 1 || c != 'b') {
        user_exit(1);
    }
    /* 逐级缩小申请量直到页池耗尽，验证 exec 失败仍能使用旧映像和 fd。 */
    uintptr_t original = user_brk(0);
    uintptr_t top = original;
    for (uintptr_t step = 1UL << 20; step >= 4096; step >>= 1) {
        while (user_brk(top + step) == top + step) {
            top += step;
        }
    }
    if (top == original || user_exec("check") != -1 || user_brk(0) != top ||
        user_brk(original) != original) {
        user_exit(4);
    }
    user_write("exec rollback ok\n", 17);
    user_exec("check");
    user_exit(2);
}
