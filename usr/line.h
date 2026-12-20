#ifndef UCORE_LINE_H
#define UCORE_LINE_H

#include <stddef.h>

/* 返回行长度，不含换行。-1 表示 I/O 失败，-2 表示整行已丢弃。 */
long user_read_line(char *line, size_t capacity);
long user_write_all(long fd, const void *data, size_t size);

#endif
