#include "../usr/stdlib.h"
#include "../usr/syscall.h"
#include "../src/user_layout.h"

enum { PAGE = 4096 };

void user_main(void)
{
    uintptr_t base = user_brk(0);
    free(NULL);
    if (malloc(0) != NULL || malloc(SIZE_MAX) != NULL ||
        malloc(SIZE_MAX - 15) != NULL || user_brk(0) != base) {
        user_exit(1);
    }

    unsigned char *a = malloc(17);
    unsigned char *b = malloc(512);
    unsigned char *c = malloc(PAGE + 1);
    if (a == NULL || b == NULL || c == NULL ||
        (uintptr_t)a % _Alignof(max_align_t) || (uintptr_t)b % _Alignof(max_align_t) ||
        (uintptr_t)c % _Alignof(max_align_t)) {
        user_exit(2);
    }
    a[16] = 42;
    c[0] = 23;
    c[PAGE] = 99;
    uintptr_t top = user_brk(0);
    uintptr_t hole = (uintptr_t)b;
    free(b);
    unsigned char *left = malloc(64);
    unsigned char *right = malloc(128);
    if ((uintptr_t)left != hole || right == NULL || user_brk(0) != top) {
        user_exit(3);
    }
    left[63] = 7;
    right[127] = 8;
    user_yield();
    if (left[63] != 7 || right[127] != 8 || a[16] != 42 || c[0] != 23 || c[PAGE] != 99) {
        user_exit(4);
    }

    /* 释放中间块时，两侧都是空闲块。合并后应能重新容纳整个请求。 */
    free(left);
    free(right);
    b = malloc(512);
    if ((uintptr_t)b != hole || user_brk(0) != top) {
        user_exit(5);
    }
    b[511] = 11;
    if (malloc(USER_STACK_GUARD) != NULL || user_brk(0) != top ||
        b[511] != 11 || c[PAGE] != 99) {
        user_exit(6);
    }

    free(b);
    free(c);
    if (user_brk(0) >= top || a[16] != 42) {
        user_exit(7);
    }
    free(a);
    if (user_brk(0) != base) {
        user_exit(8);
    }
    void *again = malloc(1);
    if (again == NULL) {
        user_exit(9);
    }
    free(again);
    user_exit(user_brk(0) == base ? 0 : 10);
}
