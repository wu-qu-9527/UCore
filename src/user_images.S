    .section .rodata.user_images, "a", @progbits

    .macro embed_app name, path
    .globl user_\name\()_elf_start, user_\name\()_elf_end
user_\name\()_elf_start:
    .incbin "\path"
user_\name\()_elf_end:
    .endm

    embed_app hello, build/usr/hello.elf
    embed_app sleep, build/usr/sleep.elf
    embed_app shutdown, build/usr/shutdown.elf
