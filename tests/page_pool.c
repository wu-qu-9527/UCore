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
    struct memory_map usable = {
        .ranges = {{base + PAGE, base + 3 * PAGE}, {base + 5 * PAGE, base + 7 * PAGE}},
        .count = 2,
    };
    assert(page_pool_available() == 0);
    assert(page_pool_init(&usable));
    assert(!page_pool_init(&usable));
    assert(page_pool_available() == 4);
    assert(!page_free(base + PAGE));
    assert(!page_free(base + 3 * PAGE));

    uintptr_t first = page_alloc();
    uintptr_t second = page_alloc();
    assert(first == base + PAGE && second == base + 2 * PAGE);
    assert(page_alloc() == base + 5 * PAGE);
    assert(page_alloc() == base + 6 * PAGE);
    assert(page_alloc() == 0 && page_pool_available() == 0);
    assert(!page_free(first + 1));
    assert(page_free(first) && page_free(second));
    assert(!page_free(first) && page_pool_available() == 2);
    assert(page_alloc() == second && page_alloc() == first);
    for (size_t i = PAGE; i < 3 * PAGE; ++i) {
        assert(ram[i] == 0);
    }
    assert(ram[3 * PAGE] == 0xaa && ram[5 * PAGE - 1] == 0xaa);
    return 0;
}
