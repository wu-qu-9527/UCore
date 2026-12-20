    .text
    .align 2
    .globl user_syscall6
    .type user_syscall6, @function
user_syscall6:
    # Translate the C arguments to the user system call ABI.
    mv a7, a0
    mv a0, a1
    mv a1, a2
    mv a2, a3
    mv a3, a4
    mv a4, a5
    mv a5, a6
    ecall
    ret
    .size user_syscall6, . - user_syscall6
