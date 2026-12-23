#include "fd.h"
#include "user_layout.h"

/* 单 hart 串行操作。即使每个任务的每个 fd 都独立打开，对象池也足够。 */
static struct open_file files[USER_TASK_LIMIT * FD_LIMIT];

int fd_allocate(struct fd_table *table, enum file_kind kind, unsigned int mode)
{
    int fd = 0;
    while (fd < FD_LIMIT && table->slots[fd]) {
        ++fd;
    }
    if (fd == FD_LIMIT) {
        return -1;
    }
    for (size_t i = 0; i < sizeof(files) / sizeof(files[0]); ++i) {
        if (!files[i].refs) {
            files[i] = (struct open_file){.refs = 1, .kind = kind, .mode = mode};
            table->slots[fd] = &files[i];
            return fd;
        }
    }
    return -1;
}

struct open_file *fd_get(const struct fd_table *table, long fd)
{
    return fd >= 0 && fd < FD_LIMIT ? table->slots[fd] : NULL;
}

int fd_close(struct fd_table *table, long fd)
{
    struct open_file *file = fd_get(table, fd);
    if (!file) {
        return -1;
    }
    table->slots[fd] = NULL;
    if (--file->refs == 0 && file->on_close) {
        void (*cleanup)(struct open_file *) = file->on_close;
        file->on_close = NULL;
        cleanup(file);
    }
    return 0;
}

void fd_close_all(struct fd_table *table)
{
    for (int fd = 0; fd < FD_LIMIT; ++fd) {
        fd_close(table, fd);
    }
}

void fd_inherit(struct fd_table *empty, const struct fd_table *parent)
{
    for (int fd = 0; fd < FD_LIMIT; ++fd) {
        struct open_file *file = parent->slots[fd];
        if (file) {
            ++file->refs;
            empty->slots[fd] = file;
        }
    }
}

bool fd_install_console(struct fd_table *empty)
{
    if (fd_allocate(empty, CONSOLE, FD_READ) != 0 ||
        fd_allocate(empty, CONSOLE, FD_WRITE) != 1 ||
        fd_allocate(empty, CONSOLE, FD_WRITE) != 2) {
        fd_close_all(empty);
        return false;
    }
    return true;
}

bool fd_pool_empty(void)
{
    for (size_t i = 0; i < sizeof(files) / sizeof(files[0]); ++i) {
        if (files[i].refs) {
            return false;
        }
    }
    return true;
}
