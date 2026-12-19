#ifndef UCORE_USER_STDLIB_H
#define UCORE_USER_STDLIB_H

#include <stddef.h>

/* 分配器独占用户堆，使用期间不要自行移动 brk。零长度或分配失败返回 NULL。 */
void *malloc(size_t size);

/* 只接受尚未释放的 malloc 返回值。free(NULL) 无操作。 */
void free(void *ptr);

#endif
