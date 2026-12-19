#include "kmalloc.h"
#include "align.h"
#include "arch/riscv/sv39.h"
#include "list.h"
#include "page_pool.h"

/* 空闲时借用槽位自身保存后继，分配后整个槽位都可以由调用者写入。 */
struct free_slot {
    struct free_slot *next;
};

struct slab {
    struct list_head link;
    size_t slot_size;
    size_t used;
    struct free_slot *free;
};

enum {
    MIN_SLOT = _Alignof(max_align_t),
    MAX_SLOT = SV39_PAGE_SIZE / 4,
};

_Static_assert(MIN_SLOT >= sizeof(struct free_slot), "Free list link must fit in a slot");
_Static_assert(sizeof(struct slab) + 2 * MAX_SLOT <= SV39_PAGE_SIZE, "Slab must fit two slots");

/* 只链接还有空闲槽位的页。满页由 kfree 根据对象地址找回，空页立即归还页池。 */
static LIST_HEAD(partial_slabs);

static struct slab *new_slab(size_t slot_size)
{
    uintptr_t page = page_alloc();
    if (page == 0) {
        return NULL;
    }
    struct slab *slab = (struct slab *)page;
    slab->slot_size = slot_size;
    slab->used = 0;
    slab->free = NULL;

    /* 从页尾向前划分，保证槽位对齐，页首留给元数据。 */
    uintptr_t start = page + sizeof(struct slab);
    uintptr_t end = page + SV39_PAGE_SIZE;
    while (end - start >= slot_size) {
        end -= slot_size;
        struct free_slot *slot = (struct free_slot *)end;
        slot->next = slab->free;
        slab->free = slot;
    }
    list_add(&slab->link, &partial_slabs);
    return slab;
}

static struct slab *find_slab(size_t slot_size)
{
    struct list_head *pos;
    list_for_each(pos, &partial_slabs) {
        struct slab *slab = list_entry(pos, struct slab, link);
        if (slab->slot_size == slot_size) {
            return slab;
        }
    }
    return new_slab(slot_size);
}

void *kmalloc(size_t size)
{
    if (size == 0 || size > SV39_PAGE_SIZE) {
        return NULL;
    }
    if (size > MAX_SLOT) {
        return (void *)page_alloc();
    }

    size_t slot_size = MIN_SLOT;
    while (slot_size < size) {
        slot_size *= 2;
    }
    struct slab *slab = find_slab(slot_size);
    if (slab == NULL) {
        return NULL;
    }
    struct free_slot *slot = slab->free;
    slab->free = slot->next;
    ++slab->used;
    if (slab->free == NULL) {
        list_del(&slab->link);
    }
    return slot;
}

void kfree(void *ptr)
{
    if (ptr == NULL) {
        return;
    }
    uintptr_t page = align_down((uintptr_t)ptr, SV39_PAGE_SIZE);
    /* 小对象页的页首始终存放 slab，只有独占整页的对象才从页首开始。 */
    if ((uintptr_t)ptr == page) {
        page_free(page);
        return;
    }

    struct slab *slab = (struct slab *)page;
    if (--slab->used == 0) {
        list_del(&slab->link);
        page_free(page);
        return;
    }
    if (slab->free == NULL) {
        list_add(&slab->link, &partial_slabs);
    }
    struct free_slot *slot = ptr;
    slot->next = slab->free;
    slab->free = slot;
}
