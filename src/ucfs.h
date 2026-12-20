#ifndef UCORE_UCFS_H
#define UCORE_UCFS_H

#include "ucfs_format.h"
#include <stddef.h>

/* 每个挂载点独占工作区，须串行访问。放在静态存储区，不能放入 4 KiB 启动栈。 */
struct ucfs {
    struct block_device disk;
    bool mounted;
    uint32_t blocks;
    unsigned char super[BLOCK_SIZE];
    unsigned char bitmap[BLOCK_SIZE];
    unsigned char inodes[BLOCK_SIZE];
    unsigned char root[BLOCK_SIZE];
    unsigned char scratch[BLOCK_SIZE];
};

/* 仅读取和验证磁盘，不格式化或修复损坏的镜像。 */
bool ucfs_mount(struct ucfs *fs, struct block_device disk);

#endif
