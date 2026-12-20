#include "ucfs.h"
#include "memory.h"

static bool read_block(struct ucfs *fs, uint32_t block, unsigned char *data)
{
    uint64_t first;
    if (!block_sector(block, fs->disk.sectors, &first)) {
        return false;
    }
    for (unsigned int i = 0; i < SECTORS_PER_BLOCK; ++i) {
        if (!fs->disk.read_sector(fs->disk.context, first + i, data + i * SECTOR_SIZE)) {
            return false;
        }
    }
    return true;
}

static bool allocated(const struct ucfs *fs, uint32_t block)
{
    return (fs->bitmap[block / 8] & (1u << (block % 8))) != 0;
}

static bool valid_layout(struct ucfs *fs)
{
    const unsigned char *s = fs->super;
    fs->blocks = get_u32(s + SB_BLOCKS);
    /* v1 固定各区起点，逐项核对同时排除区域重叠和根目录越界。 */
    return !memcmp(s + SB_MAGIC, "UCFS", 4) && get_u32(s + SB_VERSION) == UCFS_VERSION &&
           fs->blocks > FIRST_DATA && fs->blocks <= MAX_BLOCKS &&
           (uint64_t)fs->blocks * SECTORS_PER_BLOCK == fs->disk.sectors &&
           get_u32(s + SB_BITMAP) == BITMAP_BLOCK && get_u32(s + SB_INODES) == INODE_BLOCK &&
           get_u32(s + SB_ROOT) == ROOT_BLOCK && get_u32(s + SB_DATA) == FIRST_DATA;
}

static bool valid_counts(const struct ucfs *fs)
{
    uint32_t free_blocks = 0;
    for (uint32_t b = 0; b < fs->blocks; ++b) {
        if (!allocated(fs, b)) {
            if (b < FIRST_DATA) {
                return false;
            }
            ++free_blocks;
        }
    }
    uint32_t free_inodes = 0;
    for (size_t i = 0; i < INODE_COUNT; ++i) {
        uint32_t used = get_u32(fs->inodes + i * RECORD_SIZE + INODE_USED);
        if (used > 1) {
            return false;
        }
        free_inodes += used == 0;
    }
    return free_blocks == get_u32(fs->super + SB_FREE_BLOCKS) &&
           free_inodes == get_u32(fs->super + SB_FREE_INODES);
}

bool ucfs_mount(struct ucfs *fs, struct block_device disk)
{
    fs->mounted = false;
    fs->disk = disk;
    if (!disk.read_sector || !read_block(fs, SUPER_BLOCK, fs->super) || !valid_layout(fs) ||
        !read_block(fs, BITMAP_BLOCK, fs->bitmap) || !read_block(fs, INODE_BLOCK, fs->inodes) ||
        !read_block(fs, ROOT_BLOCK, fs->root) || !valid_counts(fs)) {
        return false;
    }
    fs->mounted = true;
    return true;
}
