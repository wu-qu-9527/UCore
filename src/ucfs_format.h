#ifndef UCORE_UCFS_FORMAT_H
#define UCORE_UCFS_FORMAT_H

#include "block.h"

/* UCFS v1。磁盘字段按字节偏移访问，不依赖 C 结构体填充和宿主机字节序。 */
enum {
    UCFS_VERSION = 1,
    BLOCK_SIZE = 4096,
    SECTORS_PER_BLOCK = BLOCK_SIZE / SECTOR_SIZE,
    SUPER_BLOCK = 0,
    BITMAP_BLOCK = 1,
    INODE_BLOCK = 2,
    ROOT_BLOCK = 3,
    FIRST_DATA = 4,
    MAX_BLOCKS = BLOCK_SIZE * 8,
    RECORD_SIZE = 64,
    INODE_COUNT = BLOCK_SIZE / RECORD_SIZE,
    NAME_SIZE = 32,
    DIRECT_COUNT = 8,
    MAX_FILE_SIZE = DIRECT_COUNT * BLOCK_SIZE,
};

enum {
    SB_MAGIC = 0, SB_VERSION = 4, SB_BLOCKS = 8, SB_BITMAP = 12,
    SB_INODES = 16, SB_ROOT = 20, SB_DATA = 24, SB_FREE_BLOCKS = 28,
    SB_FREE_INODES = 32,
    INODE_USED = 0, INODE_SIZE = 4, INODE_DIRECT = 8,
    ENTRY_INODE = 0, ENTRY_NAME = 4,
};

static inline uint32_t get_u32(const unsigned char *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static inline void put_u32(unsigned char *p, uint32_t value)
{
    for (unsigned int i = 0; i < 4; ++i) {
        p[i] = (unsigned char)(value >> (8 * i));
    }
}

/* 整块必须落在设备范围内。先用除法检查，避免乘法溢出。 */
static inline bool block_sector(uint64_t block, uint64_t sectors, uint64_t *first)
{
    if (block >= sectors / SECTORS_PER_BLOCK) {
        return false;
    }
    *first = block * SECTORS_PER_BLOCK;
    return true;
}

#endif
