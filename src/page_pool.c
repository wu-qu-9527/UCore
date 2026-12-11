#include "page_pool.h"

#include "memory.h"

#include <stdint.h>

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
