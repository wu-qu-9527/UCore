#include "line.h"
#include "syscall.h"
#include <stdbool.h>

long user_write_all(long fd, const void *data, size_t size)
{
    const unsigned char *next = data;
    while (size) {
        long n = user_write_fd(fd, next, size);
        if (n <= 0) {
            return -1;
        }
        next += n;
        size -= n;
    }
    return 0;
}

long user_read_line(char *line, size_t capacity)
{
    static bool after_cr;
    size_t length = 0;
    bool discard = false;
    if (!line || !capacity) {
        return -1;
    }
    for (;;) {
        unsigned char c;
        if (user_read(0, &c, 1) != 1) {
            return -1;
        }
        bool skip = after_cr && c == '\n';
        after_cr = c == '\r';
        if (skip) {
            continue;
        }
        if (c == '\r' || c == '\n') {
            if (user_write_all(1, "\n", 1)) {
                return -1;
            }
            line[length] = 0;
            return discard ? -2 : (long)length;
        }
        if (discard) {
            continue;
        }
        if (c == '\b' || c == 127) {
            if (length) {
                --length;
                if (user_write_all(1, "\b \b", 3)) {
                    return -1;
                }
            }
        } else if (length == capacity - 1 || !c) {
            /* 不执行截断的命令，也不把剩余输入当成下一条命令。 */
            discard = true;
        } else {
            line[length++] = c;
            if (user_write_all(1, &c, 1)) {
                return -1;
            }
        }
    }
}
