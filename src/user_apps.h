#ifndef UCORE_USER_APPS_H
#define UCORE_USER_APPS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

struct user_app {
    const char *name;
    const unsigned char *start;
    const unsigned char *end;
};

extern const struct user_app user_apps[];

/* 当前只支持一个可读、可执行的 PT_LOAD 段。 */
struct user_image {
    /* e_entry，程序开始执行时的用户虚拟地址，可以位于段内。 */
    uintptr_t entry;
    /* p_vaddr，装载段在用户虚拟地址空间中的起始地址。 */
    uintptr_t vaddr;
    /* 指向内嵌 ELF 起始地址加 p_offset 处的段内容，解析时不复制这些字节。 */
    const unsigned char *data;
    /* p_filesz，从 data 复制到装载段起始位置的字节数。 */
    size_t filesz;
    /* p_memsz，段在内存中的总字节数，超出 filesz 的尾部需补零。 */
    size_t memsz;
};

/* 只校验并提取装载信息，不分配用户内存。失败时保持 image 不变。 */
bool user_app_parse(const struct user_app *app, struct user_image *image);

#endif
