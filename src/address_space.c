#include "address_space.h"
#include "arch/riscv/sv39.h"
#include "memory.h"
#include "page_pool.h"
#include "user_layout.h"

_Static_assert(USER_STACK_SIZE == SV39_PAGE_SIZE, "Each user stack must fit one pool page");
_Static_assert(USER_CODE_BASE % SV39_PAGE_SIZE == 0 && USER_CODE_SIZE % SV39_PAGE_SIZE == 0 &&
               USER_STACK_BASE % SV39_PAGE_SIZE == 0, "User mappings must be page aligned");
_Static_assert(USER_CODE_BASE + USER_CODE_SIZE <= USER_STACK_BASE, "User code overlaps stack");

/* 暂时为每个槽保留完整的代码窗口。 */
static _Alignas(SV39_PAGE_SIZE) unsigned char user_code[USER_TASK_COUNT][USER_CODE_SIZE];

bool address_space_init(struct address_space *space, size_t slot, const struct user_image *image)
{
    if (space->root != 0 || image->vaddr != USER_CODE_BASE ||
        image->filesz > image->memsz || image->memsz > USER_CODE_SIZE) {
        return false;
    }

    /* 先取得任务槽，后续任一步失败都可以沿用正常退出时的清理路径。 */
    uintptr_t root = sv39_init_user(slot);
    if (root == 0) {
        return false;
    }
    space->root = root;
    space->slot = slot;

    unsigned char *code = user_code[slot];
    if (!sv39_map_range(root, image->vaddr, (uintptr_t)code, USER_CODE_SIZE,
                        PTE_USER | PTE_READ | PTE_EXECUTE)) {
        goto fail;
    }
    space->stack_page = page_alloc();
    if (space->stack_page == 0 ||
        !sv39_map(root, USER_STACK_BASE, space->stack_page, PTE_USER | PTE_READ | PTE_WRITE)) {
        goto fail;
    }
    /* 整个窗口对用户可读，复用任务槽时也要清除段末尾以外的旧内容。 */
    memcpy(code, image->data, image->filesz);
    memset(code + image->filesz, 0, USER_CODE_SIZE - image->filesz);
    return true;

fail:
    address_space_destroy(space);
    return false;
}

void address_space_destroy(struct address_space *space)
{
    if (space->root == 0) {
        return;
    }

    /* 先断开映射并回收私有页表，再归还栈页，避免旧映射指向已复用的页。 */
    sv39_unmap_user(space->slot);
    if (space->stack_page != 0) {
        page_free(space->stack_page);
    }
    *space = (struct address_space){0};
}
