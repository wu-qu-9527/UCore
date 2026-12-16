/* cc -std=c11 -Wall -Wextra tests/page_pool.c src/page_pool.c -o build/test-page-pool && ./build/test-page-pool */
#include <assert.h>
#include <string.h>
#include "../src/arch/riscv/sv39.h"
#include "../src/page_pool.h"

enum { PAGE = SV39_PAGE_SIZE };
static _Alignas(PAGE) unsigned char ram[8 * PAGE];

int main(void)
{
    uintptr_t base = (uintptr_t)ram;
    memset(ram, 0xaa, sizeof(ram));
    struct memory_map usable = {0};
    assert(page_pool_available() == 0 && page_alloc() == 0);
    assert(!page_pool_init(&usable));

    /* 第二、三区间并列最大，只使用起始地址较低的第二段。 */
    usable = (struct memory_map){
        .ranges = {{base, base + PAGE}, {base + 2 * PAGE, base + 4 * PAGE},
                   {base + 5 * PAGE, base + 7 * PAGE}},
        .count = 3,
    };
    assert(page_pool_init(&usable));
    assert(!page_pool_init(&usable));
    struct memory_range pool = page_pool_range();
    assert(pool.start == base + 2 * PAGE && pool.end == base + 4 * PAGE);
    assert(page_pool_available() == 2);
    assert(!page_free(pool.start));

    uintptr_t first = page_alloc();
    uintptr_t second = page_alloc();
    assert(first == pool.start && second == pool.start + PAGE);
    assert(page_alloc() == 0 && page_pool_available() == 0);
    assert(!page_free(base) && !page_free(pool.end) && !page_free(base + 5 * PAGE));
    assert(!page_free(first + 1));
    assert(page_free(first) && page_free(second));
    assert(!page_free(first) && page_pool_available() == 2);
    assert(page_alloc() == second && page_alloc() == first);
    for (size_t i = 0; i < sizeof(ram); ++i) {
        assert(ram[i] == (i >= 2 * PAGE && i < 4 * PAGE ? 0 : 0xaa));
    }
    return 0;
}
