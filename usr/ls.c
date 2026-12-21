#include "line.h"
#include "syscall.h"
#include "../src/memory.h"

static int list_directory(long fd)
{
    _Alignas(8) unsigned char buffer[128];
    for (;;) {
        long bytes = user_getdents64(fd, buffer, sizeof(buffer));
        if (bytes < 0) {
            user_write_all(2, "ls: getdents64 failed\n", 22);
            return 1;
        }
        if (!bytes) {
            return 0;
        }

        /* 一批记录长度各异，d_reclen 包含文件名和对齐填充。 */
        for (size_t offset = 0; offset < (size_t)bytes;) {
            const struct linux_dirent64 *entry = (const void *)(buffer + offset);
            offset += entry->d_reclen;
            if (entry->d_name[0] == '.') {
                continue;
            }
            if (user_write_all(1, entry->d_name, strlen(entry->d_name)) ||
                user_write_all(1, "\n", 1)) {
                return 1;
            }
        }
    }
}

void user_main(void)
{
    long fd = user_open(".", O_RDONLY | O_DIRECTORY);
    if (fd < 0) {
        user_write_all(2, "ls: cannot open .\n", 18);
        user_exit(1);
    }
    int status = list_directory(fd);
    if (user_close(fd)) {
        status = 1;
    }
    user_exit(status);
}
