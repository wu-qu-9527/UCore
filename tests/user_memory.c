#include <assert.h>
#include "../src/syscall_abi.h"
#include <string.h>
#include "../src/address_space.h"
#include "../src/arch/riscv/sv39.h"
#include "../src/page_pool.h"
#include "../src/user_layout.h"
#include "../src/user_memory.h"

enum {
    PAGE = SV39_PAGE_SIZE,
    BASE = 0x10000,
    RW = PTE_READ | PTE_WRITE,
    RX = PTE_READ | PTE_EXECUTE,
};

static _Alignas(PAGE) unsigned char ram[32 * PAGE] __attribute__((section(".test_ram")));
static _Alignas(PAGE) uint64_t root_table[512];
static _Alignas(PAGE) uint64_t other_root_table[512];
static struct address_space space;
static struct address_space other;
static uintptr_t pages[6];
static uintptr_t other_page;

void sv39_flush(void)
{
}

static unsigned char pattern(size_t offset)
{
    return (unsigned char)((offset / PAGE * 53 + offset % PAGE) % 251);
}

static unsigned char other_pattern(size_t offset)
{
    return (unsigned char)(255 - offset % 251);
}

static void fill_pages(void)
{
    for (size_t i = 0; i < 7; ++i) {
        uintptr_t page = i < 6 ? pages[i] : other_page;
        for (size_t j = 0; j < PAGE; ++j) {
            ((unsigned char *)page)[j] = i < 6 ? pattern(i * PAGE + j) : other_pattern(j);
        }
    }
}

static void check_pattern(uintptr_t address, size_t size)
{
    size_t start = address - BASE;
    for (size_t i = 0; i < size; ++i) {
        size_t offset = start + i;
        uintptr_t page = pages[offset / PAGE];
        assert(((unsigned char *)page)[offset % PAGE] == pattern(offset));
    }
}

static void test_zero_and_invalid(void)
{
    unsigned char output[8];
    unsigned char input[8] = {0};
    struct address_space empty = {0};
    memset(output, 0xa5, sizeof(output));

    assert(copy_from_user(NULL, NULL, UINTPTR_MAX, 0));
    assert(copy_to_user(NULL, UINTPTR_MAX, NULL, 0));
    assert(!copy_from_user(NULL, output, BASE, 1));
    assert(!copy_to_user(NULL, BASE, input, 1));
    assert(!copy_from_user(&empty, output, BASE, 1));
    assert(!copy_to_user(&empty, BASE, input, 1));
    assert(!copy_from_user(&space, NULL, BASE, 1));
    assert(!copy_to_user(&space, BASE, NULL, 1));

    assert(!copy_from_user(&space, output, UINTPTR_MAX - 1, 4));
    assert(!copy_to_user(&space, UINTPTR_MAX - 1, input, 4));
    assert(!copy_from_user(&space, output, 0, 1));
    assert(!copy_from_user(&space, output, BASE + 6 * PAGE, 1));
    assert(!copy_from_user(&space, output, BASE + 4 * PAGE, 1));
    assert(!copy_from_user(&space, output, USER_STACK_GUARD, 1));
    assert(!copy_to_user(&space, BASE + 2 * PAGE, input, 1));
    assert(!copy_to_user(&space, BASE + 3 * PAGE, input, 1));
    assert(!copy_to_user(&space, BASE + 4 * PAGE, input, 1));
    assert(!copy_to_user(&space, BASE + 6 * PAGE, input, 1));
    assert(!copy_to_user(&space, USER_STACK_GUARD, input, 1));
    for (size_t i = 0; i < sizeof(output); ++i) {
        assert(output[i] == 0xa5);
    }
    check_pattern(BASE, 6 * PAGE);

    /* 前缀有效、后缀无权限或未映射时，不能复制前缀。 */
    assert(!copy_from_user(&space, output, BASE + 4 * PAGE - 2, 4));
    for (size_t i = 0; i < sizeof(output); ++i) {
        assert(output[i] == 0xa5);
    }
    assert(!copy_from_user(&space, output, BASE + 6 * PAGE - 2, 4));
    for (size_t i = 0; i < sizeof(output); ++i) {
        assert(output[i] == 0xa5);
    }
    assert(!copy_to_user(&space, BASE + 2 * PAGE - 4, input, 8));
    check_pattern(BASE, 6 * PAGE);
}

static void test_read(void)
{
    unsigned char output[3 * PAGE + 32];
    const uintptr_t start = BASE + PAGE - 13;
    const size_t size = 2 * PAGE + 31;
    memset(output, 0xa5, sizeof(output));

    assert(copy_from_user(&space, output + 7, start, size));
    for (size_t i = 0; i < size; ++i) {
        assert(output[7 + i] == pattern(start - BASE + i));
    }
    for (size_t i = 0; i < 7; ++i) {
        assert(output[i] == 0xa5);
    }
    for (size_t i = 7 + size; i < sizeof(output); ++i) {
        assert(output[i] == 0xa5);
    }

    unsigned char byte = 0;
    assert(copy_from_user(&space, &byte, BASE + PAGE - 1, 1));
    assert(byte == pattern(PAGE - 1));
    assert(copy_from_user(&space, output, BASE + 3 * PAGE, 1));
    assert(output[0] == pattern(3 * PAGE));
    assert(copy_from_user(&space, output, BASE + 2 * PAGE, PAGE));
    for (size_t i = 0; i < PAGE; ++i) {
        assert(output[i] == pattern(2 * PAGE + i));
    }
}

static void test_write(void)
{
    unsigned char input[PAGE + 64];
    const uintptr_t start = BASE + PAGE - 9;
    const size_t size = PAGE;
    for (size_t i = 0; i < sizeof(input); ++i) {
        input[i] = (unsigned char)(0x80 + i * 3);
    }

    assert(copy_to_user(&space, start, input, size));
    for (size_t i = 0; i < 2 * PAGE; ++i) {
        size_t relative = start - BASE;
        unsigned char expected = pattern(i);
        if (i >= relative && i < relative + size) {
            expected = input[i - relative];
        }
        assert(((unsigned char *)pages[i / PAGE])[i % PAGE] == expected);
    }
}

static void test_other_address_space(void)
{
    unsigned char first = 0;
    unsigned char second = 0;
    assert(copy_from_user(&space, &first, BASE, 1));
    assert(copy_from_user(&other, &second, BASE, 1));
    assert(first == pattern(0) && second == other_pattern(0));

    second ^= 0xff;
    assert(copy_to_user(&other, BASE, &second, 1));
    assert(*(unsigned char *)other_page == second);
    assert(*(unsigned char *)pages[0] == pattern(0));
}

int main(void)
{
    struct memory_map usable = {
        .ranges = {{(uintptr_t)ram, (uintptr_t)ram + sizeof(ram)}},
        .count = 1,
    };
    assert(page_pool_init(&usable));

    pages[0] = page_alloc();
    uintptr_t gap = page_alloc();
    pages[1] = page_alloc();
    pages[2] = page_alloc();
    pages[3] = page_alloc();
    pages[4] = page_alloc();
    pages[5] = page_alloc();
    other_page = page_alloc();
    assert(gap != 0 && other_page != 0);
    assert(pages[1] != pages[0] + PAGE);

    space.root = (uintptr_t)root_table;
    other.root = (uintptr_t)other_root_table;
    const unsigned int permissions[] = {
        RW | PTE_USER,
        RW | PTE_USER,
        RX | PTE_USER,
        PTE_READ | PTE_USER,
        RW,
        PTE_READ | PTE_USER,
    };
    for (size_t i = 0; i < 6; ++i) {
        assert(sv39_map(space.root, BASE + i * PAGE, pages[i], permissions[i]));
    }
    assert(sv39_map(other.root, BASE, other_page, RW | PTE_USER));
    fill_pages();

    test_zero_and_invalid();
    test_read();
    test_other_address_space();
    test_write();

    char name[NAME_SIZE];
    uintptr_t end = BASE + PAGE;
    assert(copy_to_user(&space, end - 2, "abcd", 5));
    assert(copy_user_name(&space, name, end - 2) == 0 && !strcmp(name, "abcd"));
    assert(copy_to_user(&space, BASE, "a/b", 4));
    assert(copy_user_name(&space, name, BASE) == -ENOENT &&
           copy_user_name(&space, name, BASE + 3) == -ENOENT);
    char *tail = (char *)pages[3] + PAGE - NAME_SIZE;
    memset(tail, 'a', NAME_SIZE);
    assert(copy_user_name(&space, name, BASE + 4 * PAGE - NAME_SIZE) == -ENAMETOOLONG);
    assert(copy_user_name(&space, name, BASE + 4 * PAGE - 2) == -EFAULT);
    tail[NAME_SIZE - 1] = 0;
    assert(copy_user_name(&space, name, BASE + 4 * PAGE - NAME_SIZE) == 0);
    assert(copy_user_name(&space, name, UINTPTR_MAX) == -EFAULT);
    return 0;
}
