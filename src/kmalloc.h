#ifndef UCORE_KMALLOC_H
#define UCORE_KMALLOC_H

#include <stddef.h>

/*
 * 从已初始化的物理页池分配内核对象，按 max_align_t 对齐，内容未初始化。
 * 长度为零、超过一页或内存不足时返回 NULL。调用方须串行访问内核堆和页池。
 */
void *kmalloc(size_t size);

/* 仅接受 kmalloc 返回且尚未释放的指针，允许传入 NULL。 */
void kfree(void *ptr);

#endif
