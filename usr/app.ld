OUTPUT_ARCH(riscv)
ENTRY(user_main)

PHDRS
{
    image PT_LOAD FLAGS(5);
}

SECTIONS
{
    /* The virtual code window is defined in src/user_layout.h. */
    . = 0x10000;
    .text : { *(.text .text.*) } :image
    .rodata : { *(.rodata .rodata.* .srodata .srodata.*) } :image

    ASSERT(. <= 0x14000, "User app exceeds its code window")

    .data : { *(.data .data.* .sdata .sdata.*) } :NONE
    .bss : { *(.bss .bss.* .sbss .sbss.* COMMON) } :NONE
    ASSERT(SIZEOF(.data) == 0 && SIZEOF(.bss) == 0,
           "User apps only support stack and read-only storage")
}
