#ifndef UCORE_ADDRESS_SPACE_H
#define UCORE_ADDRESS_SPACE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* 每个任务独占一个地址空间。root 为零表示尚未初始化或已经销毁。 */
struct address_space {
    uintptr_t root;
    size_t slot;
    uintptr_t stack_page;
};

/*
 * 首次使用前将 space 清零。code 是已装载的静态代码区物理地址，由调用方持有。
 * 成功后地址空间持有该槽的私有页表和一页用户栈。失败时仅回收本次申请的资源。
 */
bool address_space_init(struct address_space *space, size_t slot, uintptr_t code);

/* 须先切离该地址空间。对空地址空间可重复调用。 */
void address_space_destroy(struct address_space *space);

#endif
