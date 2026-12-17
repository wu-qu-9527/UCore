#include "../src/user_layout.h"

    .text
    .globl user_main
user_main:
    li t0, USER_STACK_GUARD
    lb t1, 0(t0)
    ebreak
