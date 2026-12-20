#include "console.h"
#include "memory.h"
#include "ucfs.h"
#include "file_io.h"
#include "arch/riscv/sbi.h"
#include "arch/riscv/sv39.h"
#include "fd.h"
#include "task.h"
#include "user_memory.h"
#include <limits.h>

static long write_console(uintptr_t address, size_t size)
{
    const struct address_space *space = task_current_space();
    unsigned char buffer[128];
    size_t written = 0;
    while (written < size) {
        /* 每次只复制当前页的数据，下一页无效时仍能输出本页的有效前缀。 */
        uintptr_t current = address + written;
        size_t page_left = SV39_PAGE_SIZE - (current & (SV39_PAGE_SIZE - 1));
        size_t bytes = size - written;
        if (bytes > sizeof(buffer)) {
            bytes = sizeof(buffer);
        }
        if (bytes > page_left) {
            bytes = page_left;
        }
        if (!copy_from_user(space, buffer, current, bytes)) {
            return written ? (long)written : -1;
        }
        for (size_t i = 0; i < bytes; ++i) {
            if (sbi_console_write_byte(buffer[i]) != 0) {
                return written ? (long)written : -1;
            }
            ++written;
        }
    }
    return (long)written;
}

/* 当前只挂载一个根目录，所有用户任务共享其工作区。 */
struct ucfs *root_fs(void)
{
    static struct ucfs root;
    return &root;
}

long sys_open(uintptr_t address, unsigned long flags)
{
    struct ucfs *fs = root_fs();
    unsigned int mode = flags & (FD_READ | FD_WRITE);
    char name[NAME_SIZE];
    if (!fs->mounted || !mode || (flags & ~(unsigned long)(FD_READ | FD_WRITE | FD_CREATE)) ||
        ((flags & FD_CREATE) && !(mode & FD_WRITE)) ||
        ((mode & FD_WRITE) && !ucfs_writable(fs)) ||
        !copy_user_name(task_current_space(), name, address)) {
        return -1;
    }
    /* 先占用槽位，避免表满时在磁盘上留下无法打开的新文件。 */
    struct fd_table *files = task_files();
    int fd = fd_allocate(files, REGULAR, mode);
    if (fd < 0) {
        return -1;
    }
    if (ucfs_size(fs, name) < 0 && (!(flags & FD_CREATE) || !ucfs_create(fs, name))) {
        fd_close(files, fd);
        return -1;
    }
    memcpy(fd_get(files, fd)->name, name, strlen(name) + 1);
    return fd;
}

/* 常规文件 I/O 在单 hart 内核中同步执行，期间不切换任务。 */
static unsigned char file_buffer[BLOCK_SIZE];

static size_t file_chunk(uintptr_t address, size_t offset, size_t left)
{
    size_t page = SV39_PAGE_SIZE - address % SV39_PAGE_SIZE;
    size_t block = BLOCK_SIZE - offset % BLOCK_SIZE;
    size_t bytes = page < block ? page : block;
    return bytes < left ? bytes : left;
}

static long transfer_file(struct open_file *file, uintptr_t address, size_t size, bool write)
{
    size_t done = 0;
    while (done < size) {
        size_t bytes = file_chunk(address + done, file->offset, size - done);
        long n;
        if (write) {
            if (!copy_from_user(task_current_space(), file_buffer, address + done, bytes)) {
                return done ? (long)done : -1;
            }
            n = ucfs_write(root_fs(), file->name, file->offset, file_buffer, bytes);
        } else {
            n = ucfs_read(root_fs(), file->name, file->offset, file_buffer, bytes);
            if (n > 0 && !copy_to_user(task_current_space(), address + done, file_buffer, n)) {
                return done ? (long)done : -1;
            }
        }
        if (n < 0) {
            return done ? (long)done : -1;
        }
        file->offset += n;
        done += n;
        if ((size_t)n < bytes) {
            break;
        }
    }
    return (long)done;
}

static bool valid_io(struct open_file *file, unsigned int mode, uintptr_t address, size_t size)
{
    return file && (file->mode & mode) && size <= LONG_MAX &&
           (!size || size - 1 <= UINTPTR_MAX - address);
}

/* 仅按行编辑器的显式请求处理 CRLF。标志跟随共享的打开对象跨越 fork/exec。 */
long sys_skip_lf(long fd)
{
    struct open_file *file = fd_get(task_files(), fd);
    if (!file || file->kind != CONSOLE || !(file->mode & FD_READ)) {
        return -1;
    }
    file->skip_lf = true;
    return 0;
}

long sys_read(long fd, uintptr_t address, size_t size)
{
    struct open_file *file = fd_get(task_files(), fd);
    if (!valid_io(file, FD_READ, address, size)) {
        return -1;
    }
    if (file->kind == CONSOLE && size) {
        const unsigned char *data;
        long n;
        for (;;) {
            n = console_peek(&data);
            if (n < 0) {
                return n;
            }
            if (!n) {
                task_wait_input();
                continue;
            }
            if (file->skip_lf) {
                file->skip_lf = false;
                if (data[0] == '\n') {
                    console_consume(1);
                    continue;
                }
            }
            break;
        }
        size_t bytes = (size_t)n < size ? (size_t)n : size;
        if (!copy_to_user(task_current_space(), address, data, bytes)) {
            return -1;
        }
        console_consume(bytes);
        return (long)bytes;
    }
    return transfer_file(file, address, size, false);
}

long sys_write(long fd, uintptr_t address, size_t size)
{
    struct open_file *file = fd_get(task_files(), fd);
    if (!valid_io(file, FD_WRITE, address, size)) {
        return -1;
    }
    if (file->kind == CONSOLE) {
        return write_console(address, size);
    }
    return transfer_file(file, address, size, true);
}

static long read_executable(const void *name, size_t offset, void *data, size_t size)
{
    return ucfs_read(root_fs(), name, offset, data, size);
}

bool disk_image_parse(const char *name, struct user_image *image)
{
    long size = ucfs_size(root_fs(), name);
    if (size < 0) {
        return false;
    }
    struct image_source source = {name, (size_t)size, read_executable};
    return user_image_parse(&source, image);
}
