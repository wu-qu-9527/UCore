    .section .rodata.user_images, "a", @progbits

    .macro embed_app name, path
    .globl user_\name\()_elf_start, user_\name\()_elf_end
user_\name\()_elf_start:
    .incbin "\path"
user_\name\()_elf_end:
    .endm

    embed_app print_a, build/usr/print_a.elf
    embed_app print_b, build/usr/print_b.elf
