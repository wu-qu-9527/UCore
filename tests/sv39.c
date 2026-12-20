#include <assert.h>
#include <string.h>
#include "../src/address_space.h"
#include "../src/arch/riscv/sv39.h"
#include "../src/page_pool.h"
#include "../src/user_layout.h"
#include "../src/user_memory.h"

enum {
    PAGE = SV39_PAGE_SIZE,
    MEGA = 1 << 21,
    GIGA = 1 << 30,
    RW = PTE_READ | PTE_WRITE,
    RX = PTE_READ | PTE_EXECUTE,
};

static _Alignas(PAGE) unsigned char ram[2 * MEGA + PAGE] __attribute__((section(".test_ram")));
static _Alignas(PAGE) uint64_t root_table[512];
static _Alignas(PAGE) uint64_t translation_root[512];
static unsigned int flushes;

void sv39_flush(void)
{
    ++flushes;
}

/* 独立核对生成的各级表项。 */
static uint64_t entry_at(uintptr_t root, uintptr_t va, unsigned int level)
{
    uint64_t *table = (uint64_t *)root;
    for (unsigned int i = 2; ; --i) {
        uint64_t entry = table[(va >> (12 + 9 * i)) & 511];
        if (i == level) {
            return entry;
        }
        assert((entry & 15) == 1);
        table = (uint64_t *)((entry >> 10) << 12);
    }
}

static void test_ranges(uintptr_t root)
{
    const uintptr_t va = GIGA - PAGE;
    const uintptr_t pa = 0x81000000;
    size_t before = page_pool_available();
    unsigned int sync = flushes;
    assert(sv39_map_range(root, va, pa, 3 * PAGE, RW));
    assert(flushes == sync + 1 && page_pool_available() == before - 4);
    for (size_t i = 0; i < 3; ++i) {
        uint64_t leaf = entry_at(root, va + i * PAGE, 0);
        assert(((leaf >> 10) << 12) == pa + i * PAGE);
        assert((leaf & 0x3ff) == (RW | 0xc1));
    }
    assert(!sv39_map(root, va, pa, PTE_READ));
    assert(!sv39_unmap_range(root, va, 4 * PAGE));
    assert(sv39_unmap_range(root, va, 3 * PAGE));
    assert(!sv39_unmap(root, va));
    assert(sv39_map(root, va, pa, PTE_READ));
    assert(page_pool_available() == before - 4);
    assert(sv39_unmap(root, va));

    /* 跨 2 MiB 边界时，后一页冲突不得留下前一页或消耗页表页。 */
    assert(sv39_map(root, 2 * MEGA, pa, RX));
    before = page_pool_available();
    assert(!sv39_map_range(root, 2 * MEGA - PAGE, pa, 2 * PAGE, RW));
    assert(entry_at(root, MEGA, 1) == 0 && page_pool_available() == before);
    assert(sv39_unmap(root, 2 * MEGA));
    assert(sv39_map_range(root, 2 * MEGA - PAGE, pa, 2 * PAGE, RW));
    assert(sv39_unmap_range(root, 2 * MEGA - PAGE, 2 * PAGE));

    /* 复用已有页表。末页为空时不能释放前两页，成功时每页归还前各同步一次。 */
    before = page_pool_available();
    assert(sv39_map_zeroed(root, va, 2 * PAGE, RW));
    sync = flushes;
    assert(!sv39_unmap_free(root, va, 3 * PAGE));
    assert(flushes == sync && page_pool_available() == before - 2);
    assert(sv39_unmap_free(root, va, 2 * PAGE));
    assert(flushes == sync + 2 && page_pool_available() == before);
    assert(entry_at(root, va, 0) == 0 && entry_at(root, va + PAGE, 0) == 0);
}

static void test_across_tables(uintptr_t root)
{
    /* 首尾各一页，中间完整覆盖一张 0 级页表，三张表共用一张 1 级页表。 */
    const uintptr_t va = 3UL * GIGA + MEGA - PAGE;
    const uintptr_t pa = 0x82000000 + MEGA - PAGE;
    const size_t size = MEGA + 2 * PAGE;

    /* 即使 VA 和 PA 同时跨入对齐的 2 MiB 区间，冲突也不能留下前缀。 */
    const uintptr_t conflict = va + GIGA;
    assert(sv39_map(root, conflict + PAGE, pa + PAGE, RX));
    size_t reserved = page_pool_available();
    unsigned int sync = flushes;
    assert(!sv39_map_range(root, conflict, pa, size, RW));
    assert(entry_at(root, conflict, 1) == 0 && page_pool_available() == reserved && flushes == sync);
    assert(sv39_unmap(root, conflict + PAGE));

    size_t before = page_pool_available();

    sync = flushes;
    assert(sv39_map_range(root, va, pa, size, RW));
    assert(page_pool_available() == before - 4 && flushes == sync + 1);
    for (size_t offset = 0; offset < size; offset += PAGE) {
        assert(((entry_at(root, va + offset, 0) >> 10) << 12) == pa + offset);
    }
    assert(entry_at(root, va - PAGE, 0) == 0 && entry_at(root, va + size, 0) == 0);
    assert(sv39_unmap_range(root, va, size));
    assert(flushes == sync + 2);

    /* 区间末尾的冲突或空洞不能改变前面的表项。 */
    uintptr_t last = va + MEGA;
    assert(sv39_map(root, last, pa, RX));
    sync = flushes;
    assert(!sv39_map_range(root, va + PAGE, pa, MEGA, RW));
    assert(flushes == sync && entry_at(root, va + PAGE, 0) == 0);
    assert(sv39_unmap(root, last));
    assert(sv39_map_range(root, va + PAGE, pa, MEGA - PAGE, RW));
    sync = flushes;
    assert(!sv39_unmap_range(root, va + PAGE, MEGA));
    assert(flushes == sync && entry_at(root, va + PAGE, 0) != 0);
    assert(sv39_unmap_range(root, va + PAGE, MEGA - PAGE));
    assert(page_pool_available() == before - 4);
}

static void test_boundaries(uintptr_t root)
{
    const uintptr_t limit = 1UL << 38;
    const uintptr_t top = UINTPTR_MAX - PAGE + 1;
    assert(!sv39_map(0, 0, 0, RW));
    assert(!sv39_map(root + 1, 0, 0, RW));
    assert(!sv39_map(root, 1, 0, RW));
    assert(!sv39_map(root, 0, 1, RW));
    assert(!sv39_map(root, 0, 0, PTE_WRITE));
    assert(!sv39_map(root, 0, 0, PTE_USER));
    assert(!sv39_map(root, 0, 0, RW | 1));
    assert(!sv39_map_range(root, 0, 0, 0, RW));
    assert(!sv39_unmap_range(root, 0, PAGE + 1));
    assert(!sv39_map(root, limit, 0, RW));
    assert(!sv39_map_range(root, limit - PAGE, 0, 2 * PAGE, RW));
    assert(!sv39_map_range(root, top, 0, 2 * PAGE, RW));
    assert(!sv39_map_range(root, 0, (1UL << 56) - PAGE, 2 * PAGE, RW));
    /* 模拟已有的 1 GiB 叶子，不能把它当作下级页表。 */
    root_table[5] = RW | 1;
    assert(!sv39_map(root, 5UL * GIGA, 0, RW));
    assert(!sv39_unmap(root, 5UL * GIGA));
    assert(root_table[5] == (RW | 1));
    root_table[5] = 0;

    assert(sv39_map(root, top, 0, PTE_EXECUTE));
    assert(sv39_unmap(root, top));
}

static void assert_translation_failure(uintptr_t root, uintptr_t va)
{
    uintptr_t physical = UINTPTR_MAX;
    unsigned int flags = ~0U;
    assert(!sv39_translate(root, va, &physical, &flags));
    assert(physical == UINTPTR_MAX && flags == ~0U);
}

static void test_translation(void)
{
    const uintptr_t root = (uintptr_t)translation_root;
    const uintptr_t va = 0x12345000;
    const uintptr_t pa = 0x81234000;
    uintptr_t physical = 0;
    unsigned int flags = 0;

    assert_translation_failure(0, va);
    assert_translation_failure(root + 1, va);
    assert_translation_failure(1UL << 56, va);
    assert_translation_failure(root, 1UL << 38);
    assert_translation_failure(root, va);
    assert(!sv39_translate(root, va, NULL, &flags));
    assert(!sv39_translate(root, va, &physical, NULL));
    assert(physical == 0 && flags == 0);

    assert(sv39_map(root, va, pa, RW | PTE_USER));
    assert(sv39_translate(root, va + 0xabc, &physical, &flags));
    assert(physical == pa + 0xabc && flags == (RW | PTE_USER));
    assert(sv39_translate(root, va, &physical, &flags));
    assert(physical == pa && flags == (RW | PTE_USER));
    assert(sv39_unmap(root, va));
    assert_translation_failure(root, va);

    /* 地址转换本身也支持无 U 位的内核叶子项。 */
    assert(sv39_map(root, va, pa, PTE_EXECUTE));
    assert(sv39_translate(root, va + 1, &physical, &flags));
    assert(physical == pa + 1 && flags == PTE_EXECUTE);
    assert(sv39_unmap(root, va));

    /* 大页、非规范地址和空表项都不能按 4 KiB 叶子转换。 */
    translation_root[5] = RW | 1;
    assert_translation_failure(root, 5UL * GIGA);
    translation_root[5] = 0;

    const uintptr_t top = UINTPTR_MAX - PAGE + 1;
    assert(sv39_map(root, top, pa, RX));
    assert(sv39_translate(root, top + PAGE - 1, &physical, &flags));
    assert(physical == pa + PAGE - 1 && flags == RX);
    assert(sv39_unmap(root, top));
}

static void check_mmio(uintptr_t root, uintptr_t va, uintptr_t expected)
{
    uintptr_t pa;
    unsigned int flags;
    assert(sv39_translate(root, va, &pa, &flags));
    assert(pa == expected && flags == RW);
}

static void test_mmio(uintptr_t root)
{
    struct memory_map memory = {.ranges = {{0x80000001, 0x88000000}}, .count = 1};
    struct memory_map devices = {0};
    struct memory_map mapped = {0};
    size_t before = page_pool_available();
    assert(sv39_map_mmio(&devices, &memory, &mapped) && mapped.count == 0);

    /* 第二个窗口无效时，第一个窗口也不能提前写入。 */
    devices.count = 2;
    devices.ranges[0] = (struct memory_range){0x10001004, 0x10002010};
    devices.ranges[1] = (struct memory_range){0x80000000, 0x80000001};
    assert(!sv39_map_mmio(&devices, &memory, &mapped));
    devices.ranges[1] = (struct memory_range){0, MEGA};
    assert(!sv39_map_mmio(&devices, &memory, &mapped));
    devices.ranges[1] = (struct memory_range){UINTPTR_MAX - 1, UINTPTR_MAX};
    assert(!sv39_map_mmio(&devices, &memory, &mapped));
    assert(page_pool_available() == before && entry_at(root, GIGA, 1) == 0);

    devices.ranges[1] = (struct memory_range){0x10008000, 0x10009000};
    /* 没有空闲页可建 0 级表时，内核根表也应保持原样。 */
    uintptr_t held[sizeof(ram) / PAGE];
    for (size_t i = 0; i < before; ++i) {
        held[i] = page_alloc();
        assert(held[i] != 0);
    }
    assert(!sv39_map_mmio(&devices, &memory, &mapped));
    assert(mapped.count == 0 && entry_at(root, GIGA, 1) == 0);
    for (size_t i = before; i > 0; --i) {
        assert(page_free(held[i - 1]));
    }

    assert(sv39_map(root, GIGA + 2 * PAGE, 0x3000, RW));
    assert(!sv39_map_mmio(&devices, &memory, &mapped));
    assert(entry_at(root, GIGA, 0) == 0);
    check_mmio(root, GIGA + 2 * PAGE, 0x3000);
    assert(sv39_unmap(root, GIGA + 2 * PAGE));
    assert(sv39_map_mmio(&devices, &memory, &mapped));
    assert(mapped.count == 2 && page_pool_available() == before - 1);
    assert(mapped.ranges[0].start == GIGA + 4 && mapped.ranges[0].end == GIGA + PAGE + 16);
    assert(mapped.ranges[1].start == GIGA + 2 * PAGE && mapped.ranges[1].end == GIGA + 3 * PAGE);
    check_mmio(root, GIGA + PAGE + 15, 0x1000200f);

    struct address_space users[2] = {0};
    unsigned char byte = 0;
    for (size_t i = 0; i < 2; ++i) {
        users[i].root = sv39_init_user(i);
        assert(users[i].root != 0);
        check_mmio(users[i].root, mapped.ranges[0].start, 0x10001004);
        check_mmio(users[i].root, mapped.ranges[1].start + 8, 0x10008008);
        assert(!copy_from_user(&users[i], &byte, mapped.ranges[0].start, 1));
        assert(!copy_to_user(&users[i], mapped.ranges[0].start, &byte, 1));
        assert(!sv39_unmap(users[i].root, GIGA));
    }
    sv39_unmap_user(0);
    check_mmio(users[1].root, GIGA + 4, 0x10001004);
    sv39_unmap_user(1);
    check_mmio(root, GIGA + 4, 0x10001004);
    assert(page_pool_available() == before - 1);
}

static void test_boot_mappings(void)
{
    uintptr_t root = sv39_init();
    uintptr_t pool = (uintptr_t)ram;
    assert(root != 0);
    assert((entry_at(root, 0x40200000, 0) & 31) == (RX | 1));
    assert((entry_at(root, 0x40202000, 0) & 31) == (RW | 1));
    assert(entry_at(root, pool - MEGA, 1) == 0);
    /* 整个页池都应逐页恒等映射，包括已分配的页。 */
    for (uintptr_t address = pool; address < pool + sizeof(ram); address += PAGE) {
        uint64_t leaf = entry_at(root, address, 0);
        assert(((leaf >> 10) << 12) == address);
        assert((leaf & 31) == (RW | 1));
    }
    assert(entry_at(root, pool + sizeof(ram), 0) == 0);
    assert(!sv39_map(root, pool + PAGE, 0, RW));
    test_mmio(root);
}

static const unsigned char code_bytes[PAGE + 1] = {0x13, [PAGE - 1] = 0xcd, [PAGE] = 0xab};
static bool short_read;

static long read_code(const void *context, size_t offset, void *out, size_t size)
{
    if (short_read && offset >= PAGE) {
        return 0;
    }
    memcpy(out, (const unsigned char *)context + offset, size);
    return size;
}

static const struct user_image image = {
    .source = {code_bytes, sizeof(code_bytes), read_code},
    .entry = USER_IMAGE_BASE,
    .segment_count = 1,
    .segments = {{
        .vaddr = USER_IMAGE_BASE,
        .filesz = sizeof(code_bytes),
        .memsz = 2 * PAGE,
        .flags = USER_READ | USER_EXECUTE,
    }},
};

static void test_address_spaces(uintptr_t data)
{
    struct address_space space = {0};
    struct address_space other = {0};
    size_t before = page_pool_available();
    short_read = true;
    assert(!address_space_init(&space, 0, &image));
    assert(space.root == 0 && page_pool_available() == before);
    short_read = false;
    struct user_image invalid = image;
    invalid.segments[0].vaddr++;
    assert(!address_space_init(&space, 0, &invalid));
    assert(space.root == 0 && page_pool_available() == before);
    assert(address_space_init(&space, 0, &image));
    uintptr_t user = space.root;
    uintptr_t stack = space.stack_page;
    assert(user != 0 && stack != 0);
    /* 首次分配时，两张映像页之间隔着一张 0 级页表。 */
    assert(space.image_page_count == 2 && page_pool_available() == before - 5);
    assert(space.image_pages[1] != space.image_pages[0] + PAGE);
    for (size_t i = 0; i < space.image_page_count; ++i) {
        uint64_t entry = entry_at(user, USER_IMAGE_BASE + i * PAGE, 0);
        assert(((entry >> 10) << 12) == space.image_pages[i]);
        assert((entry & 31) == (RX | PTE_USER | 1));
        const unsigned char *page = (const unsigned char *)space.image_pages[i];
        for (size_t j = 0; j < PAGE; ++j) {
            size_t offset = i * PAGE + j;
            assert(page[j] == (offset < image.segments[0].filesz ? code_bytes[offset] : 0));
        }
    }
    assert((entry_at(user, USER_STACK_BASE, 0) & 31) == (RW | PTE_USER | 1));
    assert(((entry_at(user, USER_STACK_BASE, 0) >> 10) << 12) == stack);

    /* 重复初始化和占用同一个槽都不能破坏已运行的任务。 */
    assert(!address_space_init(&space, 1, &image));
    assert(!address_space_init(&other, 0, &image));
    address_space_destroy(&other);
    assert(address_space_init(&other, 1, &image));
    assert(other.root != user && other.stack_page != stack);
    assert(other.image_pages[0] != space.image_pages[0]);
    assert(!sv39_unmap(user, 0x40200000));
    assert(!sv39_map(user, 0x40203000, stack, RW | PTE_USER));
    assert(sv39_map_range(user, MEGA, data, MEGA, RW | PTE_USER));
    assert(((entry_at(user, MEGA, 0) >> 10) << 12) == data);
    assert(sv39_map(user, 0, stack, RW | PTE_USER));

    address_space_destroy(&space);
    assert(space.root == 0 && space.stack_page == 0 && space.image_page_count == 0);
    assert(entry_at(user, USER_STACK_BASE, 2) == 0);
    assert(!sv39_map(user, 0, stack, RW | PTE_USER));
    /* 同一槽装入更短的程序时，上一份代码不能残留在可读的窗口中。 */
    struct user_image shorter = image;
    shorter.segments[0].filesz = shorter.segments[0].memsz = 4;
    assert(address_space_init(&space, 0, &shorter));
    assert(space.root == user);
    assert(space.image_page_count == 1);
    const unsigned char *code = (const unsigned char *)space.image_pages[0];
    assert(code[0] == 0x13 && code[PAGE - 1] == 0);
    assert(entry_at(user, USER_IMAGE_BASE + PAGE, 0) == 0);
    assert(entry_at(user, MEGA, 1) == 0 && entry_at(user, 0, 0) == 0);
    address_space_destroy(&space);
    address_space_destroy(&space);
    assert(((entry_at(other.root, USER_STACK_BASE, 0) >> 10) << 12) == other.stack_page);
    address_space_destroy(&other);
    assert(page_pool_available() == before);
    for (size_t offset = 0; offset < MEGA; offset += PAGE) {
        assert(page_free(data + offset));
    }
}

static void test_code_sizes(void)
{
    const size_t sizes[] = {1, PAGE, PAGE + 1, 4 * PAGE, USER_IMAGE_SIZE};
    const size_t counts[] = {1, 1, 2, 4, USER_IMAGE_SIZE / PAGE};
    size_t before = page_pool_available();
    struct address_space space = {0};
    struct user_image sized = image;
    struct user_segment *segment = &sized.segments[0];
    segment->filesz = 1;
    for (size_t i = 0; i < sizeof(sizes) / sizeof(sizes[0]); ++i) {
        segment->memsz = sizes[i];
        assert(address_space_init(&space, 0, &sized));
        assert(space.image_page_count == counts[i]);
        for (size_t j = 0; j < USER_IMAGE_SIZE / PAGE; ++j) {
            uint64_t entry = entry_at(space.root, USER_IMAGE_BASE + j * PAGE, 0);
            if (j < counts[i]) {
                assert(((entry >> 10) << 12) == space.image_pages[j]);
                const unsigned char *page = (const unsigned char *)space.image_pages[j];
                assert(page[0] == (j == 0 ? code_bytes[0] : 0));
            } else {
                assert(entry == 0 && space.image_pages[j] == 0);
            }
        }
        address_space_destroy(&space);
        assert(page_pool_available() == before);
    }

    segment->memsz = USER_IMAGE_SIZE + 1;
    assert(!address_space_init(&space, 0, &sized));
    segment->memsz = 1;
    segment->filesz = 2;
    assert(!address_space_init(&space, 0, &sized));
    segment->memsz = segment->filesz = 0;
    assert(!address_space_init(&space, 0, &sized));
    assert(space.root == 0 && page_pool_available() == before);
}

static void test_segments(void)
{
    struct address_space space = {0};
    size_t before = page_pool_available();
    struct user_image multi = image;
    multi.segment_count = 3;
    multi.segments[1] = (struct user_segment){
        .vaddr = USER_IMAGE_BASE + 3 * PAGE,
        .filesz = 1, .memsz = 1, .flags = USER_READ,
    };
    multi.segments[2] = (struct user_segment){
        .vaddr = USER_IMAGE_BASE + 4 * PAGE,
        .filesz = 1, .memsz = PAGE + 1, .flags = USER_READ | USER_WRITE,
    };
    assert(address_space_init(&space, 0, &multi));
    assert(space.image_page_count == 5 && space.heap_base == USER_IMAGE_BASE + 6 * PAGE);
    assert(entry_at(space.root, 0, 0) == 0);
    assert(entry_at(space.root, USER_IMAGE_BASE + 2 * PAGE, 0) == 0);
    assert(entry_at(space.root, space.heap_base, 0) == 0);
    assert(entry_at(space.root, USER_STACK_GUARD, 0) == 0);
    assert((entry_at(space.root, multi.segments[1].vaddr, 0) & 31) == (PTE_READ | PTE_USER | 1));
    for (size_t i = 0; i < 2; ++i) {
        uint64_t entry = entry_at(space.root, multi.segments[2].vaddr + i * PAGE, 0);
        assert((entry & 31) == (RW | PTE_USER | 1));
        const unsigned char *page = (const unsigned char *)((entry >> 10) << 12);
        for (size_t j = 0; j < PAGE; ++j) {
            assert(page[j] == (i == 0 && j == 0 ? code_bytes[0] : 0));
        }
    }
    struct address_space child = {0};
    assert(address_space_clone(&child, &space));
    assert(child.slot != space.slot && child.heap_base == space.heap_base);
    for (uintptr_t va = USER_IMAGE_BASE; va < space.heap_base; va += PAGE) {
        uint64_t parent_entry = entry_at(space.root, va, 0);
        uint64_t child_entry = entry_at(child.root, va, 0);
        if (parent_entry == 0) {
            assert(child_entry == 0);
        } else {
            assert((child_entry & 0x3ff) == (parent_entry & 0x3ff));
            assert((child_entry >> 10) != (parent_entry >> 10));
        }
    }
    address_space_destroy(&child);
    address_space_destroy(&space);
    multi.segments[2].vaddr = multi.segments[1].vaddr;
    assert(!address_space_init(&space, 0, &multi));
    assert(page_pool_available() == before && space.root == 0);
}

static void test_brk(void)
{
    size_t before = page_pool_available();
    struct address_space space = {0};
    assert(address_space_init(&space, 0, &image));
    uintptr_t base = space.heap_base;
    /* 固定可用页数，不依赖之前测试留下的页池容量。 */
    uintptr_t held[sizeof(ram) / PAGE];
    size_t count = 0;
    while (page_pool_available() > MEGA / PAGE) {
        held[count++] = page_alloc();
    }
    size_t available = page_pool_available();
    assert(address_space_brk(&space, 0) == base);
    assert(address_space_brk(&space, base - 1) == base);
    assert(address_space_brk(&space, USER_STACK_GUARD + 1) == base);
    assert(address_space_brk(&space, UINTPTR_MAX) == base);

    /* 数据页恰好够用，但跨 2 MiB 边界还需要一张 0 级表。 */
    uintptr_t limit = base + available * PAGE;
    assert(limit > MEGA && limit < 2 * MEGA);
    assert(address_space_brk(&space, limit) == base);
    assert(page_pool_available() == available && entry_at(space.root, base, 0) == 0);
    assert(entry_at(space.root, MEGA, 1) == 0);

    uintptr_t conflict = page_alloc();
    assert(sv39_map(space.root, base + PAGE, conflict, PTE_USER | RW));
    assert(address_space_brk(&space, base + 2 * PAGE) == base);
    assert(entry_at(space.root, base, 0) == 0 && page_pool_available() == available - 1);
    uintptr_t physical;
    unsigned int flags;
    assert(sv39_translate(space.root, base + PAGE, &physical, &flags) && physical == conflict);
    assert(sv39_unmap(space.root, base + PAGE) && page_free(conflict));

    assert(address_space_brk(&space, base + 1) == base + 1);
    assert(address_space_brk(&space, base + PAGE) == base + PAGE);
    assert(page_pool_available() == available - 1);
    assert(sv39_translate(space.root, base, &physical, &flags) && flags == (PTE_USER | RW));
    *(unsigned char *)physical = 42;
    assert(address_space_brk(&space, USER_STACK_GUARD) == base + PAGE);
    assert(*(unsigned char *)physical == 42 && page_pool_available() == available - 1);

    assert(address_space_brk(&space, limit - PAGE) == limit - PAGE);
    assert(page_pool_available() == 0);
    assert(address_space_brk(&space, base + 1) == base + 1);
    assert(*(unsigned char *)physical == 42 && entry_at(space.root, base + PAGE, 0) == 0);
    /* 收缩后保留空页表，退出时回收剩下的堆页和全部私有页表。 */
    assert(page_pool_available() == available - 2);
    address_space_destroy(&space);
    while (count > 0) {
        assert(page_free(held[--count]));
    }
    assert(page_pool_available() == before);
}

static void test_clone_exhaustion(void)
{
    struct address_space parent = {0};
    struct address_space child = {0};
    assert(address_space_init(&parent, 0, &image));
    uintptr_t end = parent.heap_base + PAGE + 1;
    assert(address_space_brk(&parent, end) == end);
    *(unsigned char *)parent.stack_page = 77;

    /* 两页映像、两页堆、一页栈和两张页表。逐步增加可用页，验证部分分配回滚。 */
    uintptr_t held[7];
    for (size_t i = 0; i < 7; ++i) {
        held[i] = page_alloc();
        assert(held[i] != 0);
    }
    for (size_t i = 0; i < 7; ++i) {
        assert(!address_space_clone(&child, &parent));
        assert(child.root == 0 && page_pool_available() == i);
        assert(parent.heap_end == end && *(unsigned char *)parent.stack_page == 77);
        assert(sv39_free_slot() == 1);
        assert(page_free(held[i]));
    }
    assert(address_space_clone(&child, &parent));
    assert(page_pool_available() == 0 && child.heap_end == end);
    assert(child.stack_page != parent.stack_page && *(unsigned char *)child.stack_page == 77);
    address_space_destroy(&child);
    address_space_destroy(&parent);
    assert(page_pool_available() == 14);
}

/* 两页映像、一页栈和两张 0 级页表。逐一模拟分配失败。 */
static void test_address_space_exhaustion(void)
{
    uintptr_t held[5];
    for (size_t i = 0; i < 5; ++i) {
        held[i] = page_alloc();
        assert(held[i] != 0);
    }
    struct address_space space = {0};
    for (size_t i = 0; i < 5; ++i) {
        assert(!address_space_init(&space, 0, &image));
        assert(space.root == 0 && space.image_page_count == 0 && space.stack_page == 0);
        assert(page_pool_available() == i);
        assert(page_free(held[i]));
    }
    assert(address_space_init(&space, 0, &image));
    assert(page_pool_available() == 0);
    address_space_destroy(&space);
    assert(page_pool_available() == 5);
}

static void test_exhaustion(uintptr_t root)
{
    while (page_pool_available() > 14) {
        assert(page_alloc() != 0);
    }
    test_clone_exhaustion();
    while (page_pool_available() > 5) {
        assert(page_alloc() != 0);
    }
    test_address_space_exhaustion();
    assert(page_alloc() != 0);

    /* 跨过 1 GiB 边界，需要两张 1 级表和两张 0 级表。 */
    const uintptr_t va = 7UL * GIGA - PAGE;
    uintptr_t last = page_alloc();
    assert(last != 0 && page_pool_available() == 3);
    unsigned int sync = flushes;
    assert(!sv39_map_range(root, va, 0, 2 * PAGE, RW));
    assert(entry_at(root, va, 2) == 0 && entry_at(root, va + PAGE, 2) == 0);
    assert(page_pool_available() == 3 && flushes == sync);

    /* 归还一页后恰好够用。页池耗尽后仍能复用已有页表。 */
    assert(page_free(last));
    assert(sv39_map_range(root, va, 0, 2 * PAGE, RW));
    assert(page_pool_available() == 0);
    assert(sv39_unmap_range(root, va, 2 * PAGE));
    assert(sv39_map(root, va, 0, RW));
    assert(sv39_unmap(root, va));
}

int main(void)
{
    struct memory_map usable = {
        .ranges = {{(uintptr_t)ram - MEGA, (uintptr_t)ram - PAGE},
                   {(uintptr_t)ram, (uintptr_t)ram + sizeof(ram)}},
        .count = 2,
    };
    assert(page_pool_init(&usable));
    /* 在创建内核页表前预留对齐的用户数据页，销毁地址空间后由测试归还。 */
    uintptr_t data = (uintptr_t)ram;
    for (size_t offset = 0; offset < MEGA; offset += PAGE) {
        assert(page_alloc() == data + offset);
    }
    test_boot_mappings();
    test_address_spaces(data);
    test_brk();
    test_code_sizes();
    test_segments();
    test_ranges((uintptr_t)root_table);
    test_across_tables((uintptr_t)root_table);
    test_boundaries((uintptr_t)root_table);
    test_translation();
    test_exhaustion((uintptr_t)root_table);
    return 0;
}
