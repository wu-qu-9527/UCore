#ifndef UCORE_CONSOLE_H
#define UCORE_CONSOLE_H

#include <stddef.h>
#include <stdint.h>

/* 单 hart 读者先查看连续字节，成功交付后再消费。0 表示需要等待输入。 */
long console_peek(const unsigned char **data);
void console_consume(size_t count);

#endif
