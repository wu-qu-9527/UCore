#ifndef UCORE_PAGE_POOL_H
#define UCORE_PAGE_POOL_H

#include <stdbool.h>

enum { PAGE_POOL_PAGE_SIZE = 4096 };

/* Return a zeroed, page-aligned kernel address, or NULL when exhausted. */
void *page_pool_alloc(void);

/* Return false if page is outside the pool, unaligned, or already free. */
bool page_pool_free(void *page);

#endif
