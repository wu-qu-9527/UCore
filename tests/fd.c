#include "../src/fd.h"
#include <assert.h>

int main(void)
{
    struct fd_table a = {0}, b = {0};
    assert(!fd_get(&a, -1) && !fd_get(&a, FD_LIMIT) && !fd_get(&a, 0));
    for (int i = 0; i < FD_LIMIT; ++i) {
        assert(fd_allocate(&a, REGULAR, FD_READ) == i);
    }
    assert(fd_allocate(&a, REGULAR, FD_READ) == -1);
    fd_inherit(&b, &a);
    struct open_file *first = fd_get(&a, 0);
    first->offset = 9;
    assert(first->refs == 2 && fd_get(&b, 0)->offset == 9 && !fd_get(&a, 1)->offset);
    assert(fd_close(&a, 0) == 0 && fd_close(&a, 0) == -1);
    assert(first->refs == 1 && fd_allocate(&a, REGULAR, FD_WRITE) == 0);
    assert(!fd_get(&a, 0)->offset && fd_get(&a, 0) != first);
    fd_close_all(&a);
    fd_close_all(&b);
    assert(!first->refs);
    return 0;
}
