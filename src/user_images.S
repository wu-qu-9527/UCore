    .section .rodata.user_images, "a", @progbits

    .macro embed_app name, path
    .globl user_\name\()_elf_start, user_\name\()_elf_end
user_\name\()_elf_start:
    .incbin "\path"
user_\name\()_elf_end:
    .endm

#ifdef USER_FAULT_TEST
    embed_app print_a, build/tests/write_rodata.elf
    embed_app print_b, build/tests/read_guard.elf
#elif defined(USER_PROCESS_TEST)
    embed_app print_a, build/tests/process_parent.elf
    embed_app print_b, build/tests/process_child.elf
#elif defined(USER_SLEEP_TEST)
    embed_app print_a, build/tests/user_sleep.elf
    embed_app print_b, build/tests/user_sleep.elf
#elif defined(USER_MALLOC_TEST)
    embed_app print_a, build/tests/user_malloc.elf
    embed_app print_b, build/tests/user_malloc.elf
#elif defined(USER_BRK_TEST)
    embed_app print_a, build/tests/user_brk.elf
    embed_app print_b, build/tests/user_brk.elf
#elif defined(USER_WRITE_TEST)
    embed_app print_a, build/tests/user_write.elf
    embed_app print_b, build/tests/user_write.elf
#else
    embed_app print_a, build/usr/print_a.elf
    embed_app print_b, build/usr/print_b.elf
#endif
