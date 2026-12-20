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

static bool valid_name(const char *name)
{
    if (!name || !name[0]) {
        return false;
    }
    for (size_t i = 0; i < NAME_SIZE; ++i) {
        if (!name[i]) {
            return true;
        }
        if (name[i] == '/') {
            return false;
        }
    }
    return false;
}

static unsigned char *inode_at(struct ucfs *fs, uint32_t number)
{
    return fs->inodes + (number - 1) * RECORD_SIZE;
}

/* 目录项在挂载时已检查，0 号 inode 保留作未找到标记。 */
static uint32_t lookup(const struct ucfs *fs, const char *name)
{
    for (size_t i = 0; i < INODE_COUNT; ++i) {
        const unsigned char *entry = fs->root + i * RECORD_SIZE;
        uint32_t number = get_u32(entry + ENTRY_INODE);
        if (number && !memcmp(entry + ENTRY_NAME, name, strlen(name) + 1)) {
            return number;
        }
    }
    return 0;
}

static uint32_t direct_block(const unsigned char *inode, size_t index)
{
    return get_u32(inode + INODE_DIRECT + index * 4);
}

/* 用工作页重建块占用关系，拒绝共享、悬空或指向元数据的指针。 */
static bool valid_directory(struct ucfs *fs)
{
    bool seen[INODE_COUNT] = {0};
    memset(fs->scratch, 0, BLOCK_SIZE);
    for (size_t i = 0; i < INODE_COUNT; ++i) {
        const unsigned char *entry = fs->root + i * RECORD_SIZE;
        uint32_t number = get_u32(entry + ENTRY_INODE);
        if (!number) {
            continue;
        }
        const char *name = (const char *)entry + ENTRY_NAME;
        if (number > INODE_COUNT || seen[number - 1] || !valid_name(name) ||
            lookup(fs, name) != number) {
            return false;
        }
        seen[number - 1] = true;
        const unsigned char *inode = inode_at(fs, number);
        uint32_t length = get_u32(inode + INODE_SIZE);
        if (length > MAX_FILE_SIZE) {
            return false;
        }
        for (size_t j = 0; j < DIRECT_COUNT; ++j) {
            uint32_t b = direct_block(inode, j);
            if (j * BLOCK_SIZE >= length) {
                if (b) {
                    return false;
                }
                continue;
            }
            if (b < FIRST_DATA || b >= fs->blocks || !allocated(fs, b) ||
                (fs->scratch[b / 8] & (1u << (b % 8)))) {
                return false;
            }
            fs->scratch[b / 8] |= 1u << (b % 8);
        }
    }
    for (size_t i = 0; i < INODE_COUNT; ++i) {
        if (seen[i] != (get_u32(inode_at(fs, i + 1) + INODE_USED) != 0)) {
            return false;
        }
    }
    for (uint32_t b = FIRST_DATA; b < fs->blocks; ++b) {
        if (allocated(fs, b) != ((fs->scratch[b / 8] & (1u << (b % 8))) != 0)) {
            return false;
        }
    }
    return true;
}

bool ucfs_mount(struct ucfs *fs, struct block_device disk)
{
    fs->mounted = false;
    fs->disk = disk;
    if (!disk.read_sector || !read_block(fs, SUPER_BLOCK, fs->super) || !valid_layout(fs) ||
        !read_block(fs, BITMAP_BLOCK, fs->bitmap) || !read_block(fs, INODE_BLOCK, fs->inodes) ||
        !read_block(fs, ROOT_BLOCK, fs->root) || !valid_counts(fs) || !valid_directory(fs)) {
        return false;
    }
    fs->mounted = true;
    return true;
}

long ucfs_read(struct ucfs *fs, const char *name, size_t offset, void *data, size_t size)
{
    if (!fs->mounted || !valid_name(name) || (!data && size)) {
        return -1;
    }
    uint32_t number = lookup(fs, name);
    if (!number) {
        return -1;
    }
    const unsigned char *inode = inode_at(fs, number);
    uint32_t length = get_u32(inode + INODE_SIZE);
    if (offset >= length) {
        return 0;
    }
    if (size > length - offset) {
        size = length - offset;
    }
    size_t done = 0;
    while (done < size) {
        size_t within = offset % BLOCK_SIZE;
        size_t chunk = BLOCK_SIZE - within;
        if (chunk > size - done) {
            chunk = size - done;
        }
        if (!read_block(fs, direct_block(inode, offset / BLOCK_SIZE), fs->scratch)) {
            return -1;
        }
        memcpy((unsigned char *)data + done, fs->scratch + within, chunk);
        offset += chunk;
        done += chunk;
    }
    return (long)done;
}
