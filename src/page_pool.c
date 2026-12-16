#include "page_pool.h"
#include "align.h"
#include "arch/riscv/sv39.h"
#include "list.h"
#include "memory.h"

/* The boot hart serializes access to the pool. */
static struct memory_range pool;
static uintptr_t next_page;
static size_t available;
/* 回收页的起始位置存放链表节点，首次分配的页无需预先写入。 */
static LIST_HEAD(recycled);

bool page_pool_init(const struct memory_map *usable)
{
    if (pool.start != 0 || usable->count == 0) {
        return false;
    }

    /* 可用区间按地址升序排列，等长时保留低地址区间。 */
    struct memory_range largest = usable->ranges[0];
    for (size_t i = 1; i < usable->count; ++i) {
        struct memory_range range = usable->ranges[i];
        if (range.end - range.start > largest.end - largest.start) {
            largest = range;
        }
    }
    pool = largest;
    next_page = pool.start;
    available = (pool.end - pool.start) / SV39_PAGE_SIZE;
    return true;
}

struct memory_range page_pool_range(void)
{
    return pool;
}

size_t page_pool_available(void)
{
    return available;
}

uintptr_t page_alloc(void)
{
    uintptr_t address;

    if (!list_empty(&recycled)) {
        struct list_head *node = recycled.next;
        list_del(node);
        address = (uintptr_t)node;
    } else {
        if (next_page == pool.end) {
            return 0;
        }
        address = next_page;
        next_page += SV39_PAGE_SIZE;
    }
    --available;
    memset((void *)address, 0, SV39_PAGE_SIZE);
    return address;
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
    if (address < pool.start || address >= next_page ||
        !is_aligned(address, SV39_PAGE_SIZE) || page_is_recycled(address)) {
        return false;
    }

    list_add((struct list_head *)address, &recycled);
    ++available;
    return true;
}
