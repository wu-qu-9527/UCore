#include "../src/fd.h"
#include <assert.h>
#include "../src/user_layout.h"

static unsigned int closed_count;
static int last_closed_handle = -1;

static void record_close(struct open_file *file)
{
    ++closed_count;
    last_closed_handle = file->socket_handle;
}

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
    for (int i = 0; i < 200; ++i) {
        assert(fd_install_console(&a));
        fd_inherit(&b, &a);
        struct open_file *output = fd_get(&b, 1);
        fd_close_all(&a);
        assert(output->refs == 1);
        fd_close_all(&b);
        assert(!output->refs);
    }
    struct fd_table pool[USER_TASK_LIMIT] = {0};
    for (int i = 0; i < USER_TASK_LIMIT * FD_LIMIT - 2; ++i) {
        assert(fd_allocate(&pool[i / FD_LIMIT], REGULAR, FD_READ) >= 0);
    }
    assert(!fd_install_console(&a) && !fd_get(&a, 0) && !fd_get(&a, 1));
    assert(fd_close(&pool[0], 0) == 0 && fd_install_console(&a));
    assert(fd_get(&a, 0)->mode == FD_READ && fd_get(&a, 1)->mode == FD_WRITE);
    assert(fd_close(&a, 1) == 0 && fd_get(&a, 2)->mode == FD_WRITE);
    fd_close_all(&a);
    for (int i = 0; i < USER_TASK_LIMIT; ++i) {
        fd_close_all(&pool[i]);
    }
    assert(fd_pool_empty());

    /* SOCKET refcount cleanup only fires when the last reference closes. */
    int sfd = fd_allocate(&a, SOCKET, FD_READ | FD_WRITE);
    assert(sfd >= 0);
    struct open_file *sock = fd_get(&a, sfd);
    sock->socket_proto = 17;
    sock->socket_handle = 3;
    sock->on_close = record_close;
    fd_inherit(&b, &a);
    assert(fd_close(&a, sfd) == 0 && closed_count == 0);
    assert(fd_close(&a, sfd) == -1 && closed_count == 0);
    assert(fd_close(&b, sfd) == 0 && closed_count == 1 && last_closed_handle == 3);
    assert(fd_pool_empty());
    return 0;
}
