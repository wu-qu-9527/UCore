#include "ucfs_internal.h"
#include "memory.h"

bool ucfs_write_block(struct ucfs *fs, uint32_t block, const unsigned char *data)
{
    uint64_t first;
    if (!fs->mounted || fs->disk.read_only || !fs->disk.write_sector || block >= fs->blocks ||
        !block_sector(block, fs->disk.sectors, &first)) {
        return false;
    }
    for (unsigned int i = 0; i < SECTORS_PER_BLOCK; ++i) {
        if (!fs->disk.write_sector(fs->disk.context, first + i, data + i * SECTOR_SIZE)) {
            return false;
        }
    }
    return true;
}

uint32_t ucfs_alloc_inode(struct ucfs *fs)
{
    unsigned char *count = fs->super + SB_FREE_INODES;
    if (!fs->mounted || fs->disk.read_only || !get_u32(count)) {
        return 0;
    }
    for (uint32_t i = 1; i <= INODE_COUNT; ++i) {
        unsigned char *inode = inode_at(fs, i);
        if (!get_u32(inode + INODE_USED)) {
            memset(inode, 0, RECORD_SIZE);
            put_u32(inode + INODE_USED, 1);
            put_u32(count, get_u32(count) - 1);
            return i;
        }
    }
    return 0;
}

static uint32_t alloc_block(struct ucfs *fs)
{
    unsigned char *count = fs->super + SB_FREE_BLOCKS;
    if (!get_u32(count)) {
        return 0;
    }
    for (uint32_t b = FIRST_DATA; b < fs->blocks; ++b) {
        if (allocated(fs, b)) {
            continue;
        }
        /* 清零成功后才发布占用位，失败的块仍然空闲，下次分配会重新清零。 */
        memset(fs->scratch, 0, BLOCK_SIZE);
        if (!ucfs_write_block(fs, b, fs->scratch)) {
            return 0;
        }
        fs->bitmap[b / 8] |= 1u << (b % 8);
        put_u32(count, get_u32(count) - 1);
        return b;
    }
    return 0;
}

void ucfs_release_from(struct ucfs *fs, unsigned char *inode, size_t first)
{
    unsigned char *count = fs->super + SB_FREE_BLOCKS;
    for (size_t i = DIRECT_COUNT; i > first; --i) {
        uint32_t b = direct_block(inode, i - 1);
        if (b) {
            fs->bitmap[b / 8] &= ~(1u << (b % 8));
            put_u32(inode + INODE_DIRECT + (i - 1) * 4, 0);
            put_u32(count, get_u32(count) + 1);
        }
    }
}

void ucfs_free_inode(struct ucfs *fs, uint32_t number)
{
    unsigned char *inode = inode_at(fs, number);
    ucfs_release_from(fs, inode, 0);
    memset(inode, 0, RECORD_SIZE);
    unsigned char *count = fs->super + SB_FREE_INODES;
    put_u32(count, get_u32(count) + 1);
}

bool ucfs_reserve(struct ucfs *fs, unsigned char *inode, size_t blocks)
{
    if (blocks > DIRECT_COUNT) {
        return false;
    }
    size_t first = 0;
    while (first < blocks && direct_block(inode, first)) {
        ++first;
    }
    for (size_t i = first; i < blocks; ++i) {
        uint32_t b = alloc_block(fs);
        if (!b) {
            /* 保留原文件的块，只撤销本次扩展。 */
            ucfs_release_from(fs, inode, first);
            return false;
        }
        put_u32(inode + INODE_DIRECT + i * 4, b);
    }
    return true;
}
