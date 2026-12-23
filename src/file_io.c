#include "align.h"
#include "console.h"
#include "syscall_abi.h"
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
            return written ? (long)written : -EFAULT;
        }
        for (size_t i = 0; i < bytes; ++i) {
            if (sbi_console_write_byte(buffer[i]) != 0) {
                return written ? (long)written : -EIO;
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

long sys_getcwd(uintptr_t address, size_t size)
{
    /* UCFS v1 只有根目录，所有进程的工作目录都是 /。 */
    static const char cwd[] = "/";
    if (size < sizeof(cwd)) {
        return -ERANGE;
    }
    if (!copy_to_user(task_current_space(), address, cwd, sizeof(cwd))) {
        return -EFAULT;
    }
    return sizeof(cwd);
}

long sys_openat(int dirfd, uintptr_t address, unsigned long flags, unsigned int mode)
{
    /* UCFS v1 只有根目录，没有权限字段。mode 占用 Linux 约定的第 4 个参数。 */
    (void)mode;
    if (dirfd != AT_FDCWD) {
        return -EBADF;
    }
    if ((flags & ~(unsigned long)(O_ACCMODE | O_CREAT | O_EXCL | O_DIRECTORY)) ||
        (flags & O_ACCMODE) == O_ACCMODE) {
        return -EINVAL;
    }
    if ((flags & O_DIRECTORY) && (flags & O_CREAT)) {
        return -EINVAL;
    }
    char name[NAME_SIZE];
    int error = copy_user_name(task_current_space(), name, address);
    if (error) {
        return error;
    }
    struct ucfs *fs = root_fs();
    if (!fs->mounted) {
        return -ENOENT;
    }
    if (ucfs_is_root(name)) {
        if ((flags & O_CREAT) && (flags & O_EXCL)) {
            return -EEXIST;
        }
        if (flags & (O_ACCMODE | O_CREAT)) {
            return -EISDIR;
        }
        int fd = fd_allocate(task_files(), DIRECTORY, FD_READ);
        return fd < 0 ? -EMFILE : fd;
    }
    static const unsigned int access[] = {FD_READ, FD_WRITE, FD_READ | FD_WRITE};
    unsigned int rights = access[flags & O_ACCMODE];
    bool exists = ucfs_size(fs, name) >= 0;
    if (exists && (flags & O_CREAT) && (flags & O_EXCL)) {
        return -EEXIST;
    }
    if (!exists && !(flags & O_CREAT)) {
        return -ENOENT;
    }
    if (flags & O_DIRECTORY) {
        return -ENOTDIR;
    }
    if (((rights & FD_WRITE) || !exists) && !ucfs_writable(fs)) {
        return -EROFS;
    }

    /* 先占用槽位，避免表满时在磁盘上留下无法打开的新文件。 */
    struct fd_table *files = task_files();
    int fd = fd_allocate(files, REGULAR, rights);
    if (fd < 0) {
        return -EMFILE;
    }
    if (!exists && !ucfs_create(fs, name)) {
        fd_close(files, fd);
        return fs->mounted ? -ENOSPC : -EIO;
    }
    memcpy(fd_get(files, fd)->name, name, strlen(name) + 1);
    return fd;
}

/* 前两个位置是虚拟的 . 和 ..，后续位置对应 UCFS 目录槽号加 2。
 * 磁盘 inode 为 1～INODE_COUNT，根目录使用独立的编号。 */
static const char *next_entry(size_t *position, struct linux_dirent64 *entry)
{
    if (*position < 2) {
        entry->d_type = DT_DIR;
        entry->d_ino = INODE_COUNT + 1;
        ++*position;
        return *position == 1 ? "." : "..";
    }

    size_t slot = *position - 2;
    uint32_t inode;
    const char *name = ucfs_next_entry(root_fs(), &slot, &inode);
    if (name) {
        entry->d_type = DT_REG;
        entry->d_ino = inode;
        *position = slot + 2;
    }
    return name;
}

long sys_getdents64(long fd, uintptr_t address, size_t size)
{
    struct open_file *file = fd_get(task_files(), fd);
    if (!file) {
        return -EBADF;
    }
    if (file->kind != DIRECTORY) {
        return -ENOTDIR;
    }
    if (!root_fs()->mounted) {
        return -EIO;
    }

    size_t done = 0;
    for (;;) {
        /* 记录长度包含 NUL 和 8 字节对齐填充。清零填充，避免泄漏内核栈内容。 */
        _Alignas(8) unsigned char record[sizeof(struct linux_dirent64) + NAME_SIZE] = {0};
        struct linux_dirent64 *entry = (struct linux_dirent64 *)record;
        size_t next = file->offset;
        const char *name = next_entry(&next, entry);
        if (!name) {
            return done;
        }
        size_t length = strlen(name) + 1;
        size_t bytes = align_up(offsetof(struct linux_dirent64, d_name) + length, 8);
        if (bytes > size - done) {
            return done ? (long)done : -EINVAL;
        }
        entry->d_reclen = bytes;
        entry->d_off = next;
        memcpy(entry->d_name, name, length);
        if (!copy_to_user(task_current_space(), address + done, record, bytes)) {
            return done ? (long)done : -EFAULT;
        }
        /* 整条记录交付成功后才推进共享偏移，失败的记录下次仍可读取。 */
        file->offset = next;
        done += bytes;
    }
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
                return done ? (long)done : -EFAULT;
            }
            if (file->offset >= MAX_FILE_SIZE) {
                return done ? (long)done : -EFBIG;
            }
            n = ucfs_write(root_fs(), file->name, file->offset, file_buffer, bytes);
        } else {
            n = ucfs_read(root_fs(), file->name, file->offset, file_buffer, bytes);
            if (n > 0 && !copy_to_user(task_current_space(), address + done, file_buffer, n)) {
                return done ? (long)done : -EFAULT;
            }
        }
        if (n < 0) {
            return done ? (long)done : -EIO;
        }
        file->offset += n;
        done += n;
        if ((size_t)n < bytes) {
            break;
        }
    }
    return (long)done;
}

static int check_io(struct open_file *file, unsigned int mode, uintptr_t address, size_t size)
{
    if (!file || !(file->mode & mode)) {
        return -EBADF;
    }
    return size > LONG_MAX || (size && size - 1 > UINTPTR_MAX - address) ? -EFAULT : 0;
}

/* 仅按行编辑器的显式请求处理 CRLF。标志跟随共享的打开对象跨越 fork/exec。 */
long sys_skip_lf(long fd)
{
    struct open_file *file = fd_get(task_files(), fd);
    if (!file || file->kind != CONSOLE || !(file->mode & FD_READ)) {
        return -EBADF;
    }
    file->skip_lf = true;
    return 0;
}

long sys_read(long fd, uintptr_t address, size_t size)
{
    struct open_file *file = fd_get(task_files(), fd);
    int error = check_io(file, FD_READ, address, size);
    if (!error && file->kind == DIRECTORY) {
        return -EISDIR;
    }
    if (!error && file->kind == SOCKET) {
        return -EINVAL;
    }
    if (error || !size) {
        return error;
    }
    if (file->kind == CONSOLE) {
        const unsigned char *data;
        long n;
        for (;;) {
            n = console_peek(&data);
            if (n < 0) {
                return -EIO;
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
            return -EFAULT;
        }
        console_consume(bytes);
        return (long)bytes;
    }
    return transfer_file(file, address, size, false);
}

long sys_write(long fd, uintptr_t address, size_t size)
{
    struct open_file *file = fd_get(task_files(), fd);
    int error = check_io(file, FD_WRITE, address, size);
    if (error || !size) {
        return error;
    }
    if (file->kind == CONSOLE) {
        return write_console(address, size);
    }
    if (file->kind == SOCKET) {
        return -EINVAL;
    }
    return transfer_file(file, address, size, true);
}

static long read_executable(const void *name, size_t offset, void *data, size_t size)
{
    return ucfs_read(root_fs(), name, offset, data, size);
}

int disk_image_parse(const char *name, struct user_image *image)
{
    long size = ucfs_size(root_fs(), name);
    if (size < 0) {
        return -ENOENT;
    }
    struct image_source source = {name, (size_t)size, read_executable};
    return user_image_parse(&source, image) ? 0 : -ENOEXEC;
}
