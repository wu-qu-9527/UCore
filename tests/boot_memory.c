/*
 * Host test with simulated RAM and boot boundaries:
 * cc -std=c11 -Wall -Wextra -no-pie tests/boot_memory.c src/boot_memory.c \
 *    -Wl,--defsym,__boot_reserved_start=0x1000,--defsym,__kernel_end=0x2000 \
 *    -o build/test-boot-memory && ./build/test-boot-memory
 */
#include <assert.h>
#include "../src/arch/riscv/sv39.h"
#include "../src/boot_memory.h"
#include "../src/kprintf.h"

enum { PAGE = SV39_PAGE_SIZE };
static _Alignas(PAGE) unsigned char ram[8 * PAGE];

void kprintf(const char *format, ...)
{
    (void)format;
}

int main(void)
{
    uintptr_t base = (uintptr_t)ram;
    /* 乱序且重叠的 RAM 区间，保留区跨越两页，首尾各有一个不完整页。 */
    struct memory_map physical = {
        .ranges = {{base + 5 * PAGE - 1, base + 8 * PAGE - 1},
                   {base + 1, base + 5 * PAGE + 1}, {0x1000, 0x2000}},
        .count = 3,
    };
    struct memory_map reserved = {
        .ranges = {{base + 4 * PAGE - 1, base + 4 * PAGE + 1}},
        .count = 1,
    };
    struct memory_map usable;
    assert(boot_memory_build(&physical, &reserved, &usable));
    assert(usable.count == 2);
    assert(usable.ranges[0].start == base + PAGE && usable.ranges[0].end == base + 3 * PAGE);
    assert(usable.ranges[1].start == base + 5 * PAGE && usable.ranges[1].end == base + 7 * PAGE);

    /* 零地址页和启动保留区不能交给页池。 */
    physical = (struct memory_map){.ranges = {{0, 3 * PAGE}}, .count = 1};
    reserved.count = 0;
    assert(boot_memory_build(&physical, &reserved, &usable));
    assert(usable.count == 1);
    assert(usable.ranges[0].start == 2 * PAGE && usable.ranges[0].end == 3 * PAGE);
    physical.ranges[0].end = 2 * PAGE;
    assert(!boot_memory_build(&physical, &reserved, &usable));
    return 0;
}
