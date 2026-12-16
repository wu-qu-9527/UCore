#include "address_space.h"
#include "arch/riscv/sv39.h"
#include "page_pool.h"
#include "user_layout.h"

_Static_assert(USER_STACK_SIZE == SV39_PAGE_SIZE, "Each user stack must fit one pool page");
_Static_assert(USER_CODE_BASE % SV39_PAGE_SIZE == 0 && USER_CODE_SIZE % SV39_PAGE_SIZE == 0 &&
               USER_STACK_BASE % SV39_PAGE_SIZE == 0, "User mappings must be page aligned");
_Static_assert(USER_CODE_BASE + USER_CODE_SIZE <= USER_STACK_BASE, "User code overlaps stack");

bool address_space_init(struct address_space *space, size_t slot, uintptr_t code)
{
    if (space->root != 0) {
        return false;
    }

    /* 先取得任务槽，后续任一步失败都可以沿用正常退出时的清理路径。 */
    uintptr_t root = sv39_init_user(slot);
    if (root == 0) {
        return false;
    }
    space->root = root;
    space->slot = slot;

    /* 静态代码区只建立映射。用户栈由页池分配，初始内容为零。 */
    if (!sv39_map_range(root, USER_CODE_BASE, code, USER_CODE_SIZE,
                        PTE_USER | PTE_READ | PTE_EXECUTE)) {
        goto fail;
    }
    space->stack_page = page_alloc();
    if (space->stack_page == 0 ||
        !sv39_map(root, USER_STACK_BASE, space->stack_page, PTE_USER | PTE_READ | PTE_WRITE)) {
        goto fail;
    }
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
