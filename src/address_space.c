#include "address_space.h"
#include "align.h"
#include "memory.h"
#include "page_pool.h"

_Static_assert(USER_STACK_SIZE == SV39_PAGE_SIZE, "Each user stack must fit one pool page");
_Static_assert(USER_IMAGE_BASE % SV39_PAGE_SIZE == 0 && USER_IMAGE_SIZE % SV39_PAGE_SIZE == 0 &&
               USER_STACK_BASE % SV39_PAGE_SIZE == 0, "User mappings must be page aligned");
_Static_assert(USER_IMAGE_BASE + USER_IMAGE_SIZE <= USER_STACK_GUARD, "User image overlaps guard");

static bool load_segment(struct address_space *space, const struct user_segment *segment,
                         const struct image_source *source)
{
    /* heap_base 在装载期间也是下一段允许使用的最低页地址。 */
    if (segment->vaddr < space->heap_base || segment->vaddr >= USER_IMAGE_BASE + USER_IMAGE_SIZE ||
        segment->memsz == 0 || segment->memsz > USER_IMAGE_BASE + USER_IMAGE_SIZE - segment->vaddr ||
        segment->filesz > segment->memsz || !is_aligned(segment->vaddr, SV39_PAGE_SIZE)) {
        return false;
    }
    unsigned int flags = PTE_USER | PTE_READ;
    if (segment->flags == (USER_READ | USER_EXECUTE)) {
        flags |= PTE_EXECUTE;
    } else if (segment->flags == (USER_READ | USER_WRITE)) {
        flags |= PTE_WRITE;
    } else if (segment->flags != USER_READ) {
        return false;
    }

    for (size_t offset = 0; offset < segment->memsz; offset += SV39_PAGE_SIZE) {
        uintptr_t page = page_alloc();
        if (page == 0) {
            return false;
        }
        /* 先记录归属，即使映射失败也能回收这一页。 */
        space->image_pages[space->image_page_count++] = page;
        if (!sv39_map(space->root, segment->vaddr + offset, page, flags)) {
            return false;
        }

        /* 页池已清零，只复制本页内来自文件的字节。 */
        if (offset < segment->filesz) {
            size_t bytes = segment->filesz - offset;
            if (bytes > SV39_PAGE_SIZE) {
                bytes = SV39_PAGE_SIZE;
            }
            if (segment->offset > SIZE_MAX - offset ||
                !image_read(source, segment->offset + offset, (void *)page, bytes)) {
                return false;
            }
        }
    }

    space->heap_base = align_up(segment->vaddr + segment->memsz, SV39_PAGE_SIZE);
    return true;
}

bool address_space_init(struct address_space *space, size_t slot, const struct user_image *image)
{
    if (space->root != 0 || image->segment_count == 0
        || image->segment_count > USER_MAX_SEGMENTS) {
        return false;
    }

    /* 先取得任务槽，后续任一步失败都可以沿用正常退出时的清理路径。 */
    uintptr_t root = sv39_init_user(slot);
    if (root == 0) {
        return false;
    }
    space->root = root;
    space->slot = slot;

    space->heap_base = USER_IMAGE_BASE;
    for (size_t i = 0; i < image->segment_count; ++i) {
        if (!load_segment(space, &image->segments[i], &image->source)) {
            goto fail;
        }
    }

    space->heap_end = space->heap_base;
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

bool address_space_clone(struct address_space *dst, const struct address_space *src)
{
    if (dst->root != 0 || src->root == 0) {
        return false;
    }
    dst->slot = sv39_free_slot();
    dst->root = sv39_init_user(dst->slot);
    if (dst->root == 0) {
        return false;
    }

    /* 装载段之间可以有空洞。只复制实际映射的页，保留每页的原始权限。 */
    uintptr_t source;
    unsigned int flags;
    for (uintptr_t va = USER_IMAGE_BASE; va < src->heap_base; va += SV39_PAGE_SIZE) {
        if (!sv39_translate(src->root, va, &source, &flags)) {
            continue;
        }
        uintptr_t page = page_alloc();
        if (page == 0) {
            goto fail;
        }
        dst->image_pages[dst->image_page_count++] = page;
        if (!sv39_map(dst->root, va, page, flags)) {
            goto fail;
        }
        memcpy((void *)page, (const void *)source, SV39_PAGE_SIZE);
    }
    if (dst->image_page_count != src->image_page_count) {
        goto fail;
    }

    dst->heap_base = dst->heap_end = src->heap_base;
    if (address_space_brk(dst, src->heap_end) != src->heap_end) {
        goto fail;
    }
    for (uintptr_t va = src->heap_base; va < src->heap_end; va += SV39_PAGE_SIZE) {
        uintptr_t target;
        if (!sv39_translate(src->root, va, &source, &flags) ||
            !sv39_translate(dst->root, va, &target, &flags)) {
            goto fail;
        }
        memcpy((void *)target, (const void *)source, SV39_PAGE_SIZE);
    }

    dst->stack_page = page_alloc();
    if (dst->stack_page == 0 ||
        !sv39_map(dst->root, USER_STACK_BASE, dst->stack_page, PTE_USER | PTE_READ | PTE_WRITE)) {
        goto fail;
    }
    memcpy((void *)dst->stack_page, (const void *)src->stack_page, SV39_PAGE_SIZE);
    return true;

fail:
    address_space_destroy(dst);
    return false;
}

uintptr_t address_space_brk(struct address_space *space, uintptr_t requested)
{
    if (space == NULL || space->root == 0) {
        return 0;
    }
    if (requested < space->heap_base || requested > USER_STACK_GUARD) {
        return space->heap_end;
    }

    uintptr_t old_end = align_up(space->heap_end, SV39_PAGE_SIZE);
    uintptr_t new_end = align_up(requested, SV39_PAGE_SIZE);
    if (new_end > old_end) {
        if (!sv39_map_zeroed(space->root, old_end, new_end - old_end,
                             PTE_USER | PTE_READ | PTE_WRITE)) {
            return space->heap_end;
        }
    } else if (new_end < old_end) {
        /* 只回收完全落在新堆顶之外的页。 */
        if (!sv39_unmap_free(space->root, new_end, old_end - new_end)) {
            return space->heap_end;
        }
    }
    space->heap_end = requested;
    return requested;
}

void address_space_destroy(struct address_space *space)
{
    if (space->root == 0) {
        return;
    }

    /* 回收堆页还需要查询页表。 */
    if (space->heap_end > space->heap_base) {
        address_space_brk(space, space->heap_base);
    }

    /* 先断开映射并回收私有页表，再归还栈页和映像页，避免旧映射指向已复用的页。 */
    sv39_unmap_user(space->slot);
    if (space->stack_page != 0) {
        page_free(space->stack_page);
    }
    for (size_t i = 0; i < space->image_page_count; ++i) {
        page_free(space->image_pages[i]);
    }
    *space = (struct address_space){0};
}
