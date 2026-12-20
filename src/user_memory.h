#ifndef UCORE_USER_MEMORY_H
#define UCORE_USER_MEMORY_H

#include "ucfs_format.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

struct address_space;

/*
 * 在内核缓冲区与任务用户虚拟地址之间复制字节，长度为零时直接成功。
 * 调用方须保证复制期间任务页表和物理页保持有效且不变。
 * 用户区间无效时返回 false，且不会开始复制。
 */
bool copy_from_user(const struct address_space *space, void *destination,
                    uintptr_t source, size_t size);
bool copy_to_user(const struct address_space *space, uintptr_t destination,
                  const void *source, size_t size);

/* 返回 0 或具体的负 errno。 */
int copy_user_name(const struct address_space *space, char name[NAME_SIZE], uintptr_t source);

#endif
