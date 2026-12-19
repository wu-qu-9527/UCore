#include "../src/arch/riscv/sv39.h"
#include "../src/kmalloc.h"
#include "../src/page_pool.h"

#include <assert.h>
#include <string.h>

enum { PAGE = SV39_PAGE_SIZE, PAGES = 12 };
static _Alignas(PAGE) unsigned char ram[PAGES * PAGE];

static void test_sizes(void)
{
    const size_t sizes[] = {1, 16, 17, 32, 33, 64, 65, 128, 129, 256,
                            257, 512, 513, 1024, 1025, PAGE - 1, PAGE};
    enum { COUNT = sizeof(sizes) / sizeof(sizes[0]) };
    unsigned char *objects[COUNT];
    for (size_t i = 0; i < COUNT; ++i) {
        objects[i] = kmalloc(sizes[i]);
        assert(objects[i] != NULL);
        assert((uintptr_t)objects[i] % _Alignof(max_align_t) == 0);
        memset(objects[i], (int)i + 1, sizes[i]);
    }
    /* 交错释放不同大小的对象，检查仍在使用的对象没有被覆盖。 */
    for (size_t parity = 0; parity < 2; ++parity) {
        for (size_t i = parity; i < COUNT; i += 2) {
            for (size_t j = 0; j < sizes[i]; ++j) {
                assert(objects[i][j] == i + 1);
            }
            kfree(objects[i]);
        }
    }
    assert(page_pool_available() == PAGES);
}

static void test_multiple_slabs(void)
{
    /* 每页可放三个 1 KiB 对象。两页都有空槽时，归还其中一页不影响另一页。 */
    unsigned char *objects[6];
    for (size_t i = 0; i < 6; ++i) {
        objects[i] = kmalloc(1024);
        assert(objects[i] != NULL);
        memset(objects[i], (int)i, 1024);
    }
    assert(page_pool_available() == PAGES - 2);
    kfree(objects[0]);
    kfree(objects[3]);
    kfree(objects[1]);
    kfree(objects[2]);
    assert(page_pool_available() == PAGES - 1);
    void *replacement = kmalloc(900);
    assert(replacement != NULL && page_pool_available() == PAGES - 1);
    memset(replacement, 0xaa, 900);
    assert(objects[4][0] == 4 && objects[5][1023] == 5);
    kfree(objects[4]);
    kfree(objects[5]);
    kfree(replacement);
    assert(page_pool_available() == PAGES);
}

static void test_full_slab(void)
{
    /* 只留一页给小对象，直到最后一个槽位用完。 */
    void *held[PAGES - 1];
    for (size_t i = 0; i < PAGES - 1; ++i) {
        held[i] = kmalloc(PAGE);
        assert(held[i] != NULL);
    }
    void *slots[PAGE / 64];
    size_t count = 0;
    void *ptr;
    while ((ptr = kmalloc(64)) != NULL) {
        assert(count < PAGE / 64);
        slots[count++] = ptr;
        memset(ptr, 0xaa, 64);
    }
    assert(count > 1 && page_pool_available() == 0);
    assert(kmalloc(PAGE) == NULL && kmalloc(128) == NULL);

    /* 满页重新加入可分配链表，即使页池耗尽也能复用相同规格的空槽。 */
    uintptr_t hole = (uintptr_t)slots[0];
    kfree(slots[0]);
    assert(page_pool_available() == 0);
    slots[0] = kmalloc(63);
    assert((uintptr_t)slots[0] == hole && kmalloc(64) == NULL);
    while (count > 0) {
        kfree(slots[--count]);
    }
    assert(page_pool_available() == 1);
    void *whole = kmalloc(PAGE);
    assert(whole != NULL && page_pool_available() == 0);
    memset(whole, 0xff, PAGE);
    kfree(whole);
    for (size_t i = 0; i < PAGES - 1; ++i) {
        kfree(held[i]);
    }
    assert(page_pool_available() == PAGES);
}

int main(void)
{
    assert(kmalloc(1) == NULL);
    uintptr_t start = (uintptr_t)ram;
    struct memory_map usable = {.ranges = {{start, start + sizeof(ram)}}, .count = 1};
    assert(page_pool_init(&usable));
    kfree(NULL);
    assert(kmalloc(0) == NULL && kmalloc(PAGE + 1) == NULL && kmalloc(SIZE_MAX) == NULL);
    assert(page_pool_available() == PAGES);
    test_sizes();
    test_multiple_slabs();
    test_full_slab();
    test_sizes();
    return 0;
}
