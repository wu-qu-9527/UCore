    .section .user.text, "ax", @progbits
    .align 2
    .globl user_syscall
    .type user_syscall, @function
user_syscall:
    # Translate the C arguments to the user system call ABI.
    mv a7, a0
    mv a0, a1
    ecall
    ret
    .size user_syscall, . - user_syscall
