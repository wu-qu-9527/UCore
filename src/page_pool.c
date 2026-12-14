#include "page_pool.h"
#include "align.h"
#include "arch/riscv/sv39.h"
#include "list.h"
#include "memory.h"

enum { PAGE_POOL_PAGE_COUNT = 64 };

/* The kernel's identity map covers these pages in every address space. */
static _Alignas(PAGE_POOL_PAGE_SIZE) unsigned char pages[PAGE_POOL_PAGE_COUNT][PAGE_POOL_PAGE_SIZE];
static bool allocated[PAGE_POOL_PAGE_COUNT];

void *page_pool_alloc(void)
{
    for (size_t index = 0; index < PAGE_POOL_PAGE_COUNT; ++index) {
        if (!allocated[index]) {
            allocated[index] = true;
            return memset(pages[index], 0, PAGE_POOL_PAGE_SIZE);
        }
    }
    return NULL;
}

bool page_pool_free(void *page)
{
    const uintptr_t offset = (uintptr_t)page - (uintptr_t)pages;
    if (offset >= sizeof(pages) || offset % PAGE_POOL_PAGE_SIZE != 0) {
        return false;
    }

    const size_t index = offset / PAGE_POOL_PAGE_SIZE;
    if (!allocated[index]) {
        return false;
    }
    allocated[index] = false;
    return true;
}

struct page_range {
    uintptr_t start;
    uintptr_t end;
    uintptr_t next;
};

/* The boot hart serializes access to the pool. */
static struct page_range pool[MAX_MEMORY_RANGES];
static size_t range_count;
static size_t available;
/* 回收页的起始位置存放链表节点，首次分配的页无需预先写入。 */
static LIST_HEAD(recycled);

bool page_pool_init(const struct memory_map *usable)
{
    if (range_count != 0) {
        return false;
    }

    range_count = usable->count;
    for (size_t i = 0; i < range_count; ++i) {
        const struct memory_range *range = &usable->ranges[i];
        pool[i] = (struct page_range){
            .start = range->start,
            .end = range->end,
            .next = range->start,
        };
        available += (range->end - range->start) / SV39_PAGE_SIZE;
    }
    return true;
}

bool page_pool_visit(bool (*visit)(uintptr_t start, uintptr_t end))
{
    for (size_t i = 0; i < range_count; ++i) {
        if (!visit(pool[i].start, pool[i].end)) {
            return false;
        }
    }
    return true;
}

size_t page_pool_available(void)
{
    return available;
}

static uintptr_t alloc_fresh_page(void)
{
    for (size_t i = 0; i < range_count; ++i) {
        struct page_range *range = &pool[i];
        if (range->next < range->end) {
            uintptr_t address = range->next;
            range->next += SV39_PAGE_SIZE;
            return address;
        }
    }
    return 0;
}

uintptr_t page_alloc(void)
{
    uintptr_t address;

    if (!list_empty(&recycled)) {
        struct list_head *node = recycled.next;
        list_del(node);
        address = (uintptr_t)node;
    } else {
        address = alloc_fresh_page();
    }

    if (address == 0) {
        return 0;
    }
    --available;
    memset((void *)address, 0, SV39_PAGE_SIZE);
    return address;
}

static bool page_was_allocated(uintptr_t address)
{
    for (size_t i = 0; i < range_count; ++i) {
        if (address >= pool[i].start && address < pool[i].next) {
            return true;
        }
    }
    return false;
}

static bool page_is_recycled(uintptr_t address)
{
    struct list_head *pos;
    list_for_each(pos, &recycled) {
        if ((uintptr_t)pos == address) {
            return true;
        }
    }
    return false;
}

bool page_free(uintptr_t address)
{
    if (address == 0 || !is_aligned(address, SV39_PAGE_SIZE)) {
        return false;
    }

    if (!page_was_allocated(address) || page_is_recycled(address)) {
        return false;
    }

    list_add((struct list_head *)address, &recycled);
    ++available;
    return true;
}
