#ifndef UCORE_UCFS_INTERNAL_H
#define UCORE_UCFS_INTERNAL_H

#include "ucfs.h"

/* 内部分配只更新挂载点中的元数据，调用者负责最终同步到磁盘。 */
bool ucfs_write_block(struct ucfs *fs, uint32_t block, const unsigned char *data);
uint32_t ucfs_alloc_inode(struct ucfs *fs);
void ucfs_free_inode(struct ucfs *fs, uint32_t number);
bool ucfs_reserve(struct ucfs *fs, unsigned char *inode, size_t blocks);
void ucfs_release_from(struct ucfs *fs, unsigned char *inode, size_t first);

static inline unsigned char *inode_at(struct ucfs *fs, uint32_t number)
{
    return fs->inodes + (number - 1) * RECORD_SIZE;
}

static inline uint32_t direct_block(const unsigned char *inode, size_t index)
{
    return get_u32(inode + INODE_DIRECT + index * 4);
}

static inline bool allocated(const struct ucfs *fs, uint32_t block)
{
    return (fs->bitmap[block / 8] & (1u << (block % 8))) != 0;
}

#endif
