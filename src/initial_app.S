#define STRINGIFY_VALUE(x) #x
#define STRINGIFY(x) STRINGIFY_VALUE(x)
    .section .rodata.user_images, "a", @progbits
    .globl initial_start, initial_end
initial_start:
    .incbin STRINGIFY(build/usr/INITIAL_APP.elf)
initial_end:
