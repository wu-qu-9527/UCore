OUTPUT_ARCH(riscv)
/* 将 boot.S 中的 _start 记录为 ELF 入口。 */
ENTRY(_start)

/* 定义加载器使用的 ELF 段。权限位为 R=4、W=2、X=1。 */
PHDRS
{
    text PT_LOAD FLAGS(5);  /* 代码和只读数据所在段，权限为 R+X。 */
    data PT_LOAD FLAGS(6);  /* 可写数据和栈所在段，权限为 R+W。 */
}

SECTIONS
{
    /* `.` 是当前位置。QEMU virt 的 RAM 从 0x80000000 开始。
       OpenSBI 加载在 RAM 起始处，这里隔开 2 MiB 放置内核。 */
    . = 0x80200000;
    __kernel_start = .;

    .text : {
        /* 把含有 _start 的启动代码放在最前面。KEEP 在启用段回收时保留它。 */
        KEEP(*(.text.boot))
        *(.text .text.*)
    } :text

    /* 编译器生成的字符串字面量等只读数据放在这里。 */
    .rodata : {
        *(.rodata .rodata.*)
    } :text

    /* 让用户代码和常量独占页面，以便单独设置 U 权限。 */
    .user_text ALIGN(0x1000) : {
        __user_text_start = .;
        *(.user.text .user.rodata)
        . = ALIGN(0x1000);
        __user_text_end = .;
    } :text

    /* 将可写段的起点对齐到 4 KiB 页边界。 */
    . = ALIGN(0x1000);
    __kernel_rw_start = .;
    .data : {
        /* 这里的可写全局变量和静态变量从 ELF 文件取得初值。 */
        *(.data .data.*)
    } :data

    /* .bss 放置初值为零的静态存储对象。NOLOAD 让该节只占用加载后的内存空间。 */
    .bss (NOLOAD) : {
        *(.bss .bss.*)
        *(COMMON)

        /* 按 RISC-V ABI 对齐到 16 字节，再为启动栈预留 4 KiB。
           栈向低地址增长，boot.S 将 sp 设为预留区的高地址边界。 */
        . = ALIGN(16);
        . += 4096;
        __stack_top = .;
    } :data

    .user_stack ALIGN(0x1000) (NOLOAD) : {
        __user_stack_start = .;
        . += 4096;
        __user_stack_top = .;
    } :data
    __kernel_end = .;

    ASSERT((__kernel_start >> 21) == ((__kernel_end - 1) >> 21),
           "Initial Sv39 mappings must fit within one 2 MiB region")
}
