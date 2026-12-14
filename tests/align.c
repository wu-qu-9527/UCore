/* cc -std=c11 -Wall -Wextra tests/align.c -o build/test-align && ./build/test-align */
#include <assert.h>
#include "../src/align.h"

int main(void)
{
    assert(is_aligned(0, 4096));
    assert(is_aligned(0x200000, 0x200000));
    assert(!is_aligned(0x201000, 0x200000));
    assert(align_down(0x1001, 4096) == 0x1000);
    assert(align_up(0x1001, 4096) == 0x2000);
    assert(align_up(0x1000, 4096) == 0x1000);

    uintptr_t result;
    const uintptr_t last = UINTPTR_MAX - 15;
    assert(align_up_checked(last - 1, 16, &result) && result == last);
    assert(align_up_checked(last, 16, &result) && result == last);
    assert(!align_up_checked(last + 1, 16, &result) && result == last);
    assert(align_up_checked(UINTPTR_MAX, 1, &result) && result == UINTPTR_MAX);
    return 0;
}
