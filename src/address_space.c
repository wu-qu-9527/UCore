#include "address_space.h"
#include "memory.h"
#include "page_pool.h"

_Static_assert(USER_STACK_SIZE == SV39_PAGE_SIZE, "Each user stack must fit one pool page");
_Static_assert(USER_CODE_BASE % SV39_PAGE_SIZE == 0 && USER_CODE_SIZE % SV39_PAGE_SIZE == 0 &&
               USER_STACK_BASE % SV39_PAGE_SIZE == 0, "User mappings must be page aligned");
_Static_assert(USER_CODE_BASE + USER_CODE_SIZE <= USER_STACK_BASE, "User code overlaps stack");

bool address_space_init(struct address_space *space, size_t slot, const struct user_image *image)
{
    if (space->root != 0 || image->vaddr != USER_CODE_BASE
        || image->memsz == 0 || image->filesz > image->memsz
        || image->memsz > USER_CODE_SIZE) {
        return false;
    }

    /* 先取得任务槽，后续任一步失败都可以沿用正常退出时的清理路径。 */
    uintptr_t root = sv39_init_user(slot);
    if (root == 0) {
        return false;
    }
    space->root = root;
    space->slot = slot;

    for (size_t offset = 0; offset < image->memsz; offset += SV39_PAGE_SIZE) {
        uintptr_t page = page_alloc();
        if (page == 0) {
            goto fail;
        }
        /* 先记录归属，即使映射失败也能回收这一页。 */
        space->code_pages[space->code_page_count++] = page;
        if (!sv39_map(root, image->vaddr + offset, page, PTE_USER | PTE_READ | PTE_EXECUTE)) {
            goto fail;
        }

        /* 页池已清零，只复制本页内来自文件的字节。 */
        if (offset < image->filesz) {
            size_t bytes = image->filesz - offset;
            if (bytes > SV39_PAGE_SIZE) {
                bytes = SV39_PAGE_SIZE;
            }
            memcpy((void *)page, image->data + offset, bytes);
        }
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

    /* 先断开映射并回收私有页表，再归还栈页和代码页，避免旧映射指向已复用的页。 */
    sv39_unmap_user(space->slot);
    if (space->stack_page != 0) {
        page_free(space->stack_page);
    }
    for (size_t i = 0; i < space->code_page_count; ++i) {
        page_free(space->code_pages[i]);
    }
    *space = (struct address_space){0};
}
