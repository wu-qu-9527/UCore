    # The linker places this executable section first in .text.
    .section .text.boot, "ax", @progbits
    # Export _start and mark its ELF symbol as a function.
    .globl _start
    .type _start, @function

_start:
    # Set sp to the 16-byte-aligned top of the downward-growing boot stack.
    la sp, __stack_top
    # Enter C with OpenSBI's hart ID in a0 and device tree address in a1.
    call kernel_main

    # If the firmware declines the shutdown request, park this hart.
1:
    wfi
    # If WFI resumes, jump back to the preceding local label 1.
    j 1b

    # Record _start's byte size in the ELF symbol table.
    .size _start, . - _start
