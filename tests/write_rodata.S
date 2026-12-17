    .section .rodata
value:
    .byte 1

    .text
    .globl user_main
user_main:
    la t0, value
    sb zero, 0(t0)
    ebreak
