#ifndef UCORE_ADDRESS_SPACE_H
#define UCORE_ADDRESS_SPACE_H

#include "arch/riscv/sv39.h"
#include "user_apps.h"
#include "user_layout.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* 每个任务独占一个地址空间。root 为零表示尚未初始化或已经销毁。 */
struct address_space {
    uintptr_t root;
    size_t slot;
    /* 按虚拟地址递增记录已分配的映像页，物理地址可以不连续。 */
    uintptr_t image_pages[USER_IMAGE_SIZE / SV39_PAGE_SIZE];
    size_t image_page_count;
    uintptr_t heap_base; /* 装载完成后固定的堆起点。 */
    uintptr_t heap_end;  /* 按字节记录的堆顶，不属于堆。 */
    uintptr_t stack_page;
};

/*
 * 首次使用前将 space 清零。image 由 user_app_parse 校验并提供。
 * 成功后地址空间持有该槽的私有页表、映像页和一页用户栈。失败时仅回收本次申请的资源。
 */
bool address_space_init(struct address_space *space, size_t slot, const struct user_image *image);

/* 为子进程复制装载段、堆和用户栈。dst 须清零，失败时释放本次分配的资源。 */
bool address_space_clone(struct address_space *dst, const struct address_space *src);

/* 请求新的堆顶，传 0 查询。返回实际堆顶，失败时保持原值。 */
uintptr_t address_space_brk(struct address_space *space, uintptr_t requested);

/* 须先切离该地址空间。对空地址空间可重复调用。 */
void address_space_destroy(struct address_space *space);

#endif
