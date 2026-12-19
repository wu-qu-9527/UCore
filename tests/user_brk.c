#include "../src/user_layout.h"
#include "../usr/syscall.h"

enum { PAGE = 4096 };

void user_main(void)
{
    uintptr_t base = user_brk(0);
    if (base <= USER_IMAGE_BASE || base > USER_IMAGE_BASE + USER_IMAGE_SIZE ||
        base % PAGE != 0 || user_brk(base - 1) != base ||
        user_brk(USER_STACK_GUARD + 1) != base || user_brk(UINTPTR_MAX) != base) {
        user_exit(1);
    }

    uintptr_t end = base + PAGE + 1;
    if (user_brk(end) != end || user_brk(0) != end) {
        user_exit(2);
    }
    volatile unsigned char *heap = (volatile unsigned char *)base;
    if (heap[0] != 0 || heap[PAGE] != 0) {
        user_exit(3);
    }
    heap[0] = 42;
    heap[PAGE] = 99;
    user_yield();
    if (heap[0] != 42 || heap[PAGE] != 99 || user_brk(base + 1) != base + 1 ||
        user_write((void *)(base + PAGE), 1) != -1) {
        user_exit(4);
    }
    if (user_brk(end) != end || heap[0] != 42 || heap[PAGE] != 0 ||
        user_brk(base) != base || user_write((void *)base, 1) != -1) {
        user_exit(5);
    }
    user_exit(0);
}
