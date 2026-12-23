#ifndef UCORE_FD_H
#define UCORE_FD_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "open_flags.h"
#include "ucfs_format.h"

enum { FD_LIMIT = 16, FD_READ = 1, FD_WRITE = 2 };
enum file_kind { CONSOLE, REGULAR, DIRECTORY, SOCKET };

/* fd 只属于一个进程。fork 后父子表项指向同一个对象，共享文件偏移。 */
struct open_file {
    unsigned int refs;
    enum file_kind kind;
    unsigned int mode;
    bool skip_lf; /* 行编辑器读到 CR 后，请求忽略紧随的一个 LF。 */
    size_t offset;
    char name[NAME_SIZE];
    int socket_proto;
    int socket_handle;
    uint64_t rcv_timeout_ticks;
    void (*on_close)(struct open_file *file);
};

struct fd_table {
    struct open_file *slots[FD_LIMIT];
};

bool fd_pool_empty(void);
bool fd_install_console(struct fd_table *empty);
int fd_allocate(struct fd_table *table, enum file_kind kind, unsigned int mode);
struct open_file *fd_get(const struct fd_table *table, long fd);
int fd_close(struct fd_table *table, long fd);
void fd_close_all(struct fd_table *table);
void fd_inherit(struct fd_table *empty, const struct fd_table *parent);

#endif
