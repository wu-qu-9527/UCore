#include "ucfs_internal.h"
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

bool ucfs_is_root(const char *name)
{
    return (name[0] == '/' && !name[1]) ||
           (name[0] == '.' && (!name[1] || (name[1] == '.' && !name[2])));
}

static bool valid_name(const char *name)
{
    if (!name || !name[0] || ucfs_is_root(name)) {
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

const char *ucfs_next_entry(const struct ucfs *fs, size_t *slot, uint32_t *inode)
{
    while (*slot < INODE_COUNT) {
        const unsigned char *entry = fs->root + *slot * RECORD_SIZE;
        ++*slot;
        *inode = get_u32(entry + ENTRY_INODE);
        if (*inode) {
            return (const char *)entry + ENTRY_NAME;
        }
    }
    return NULL;
}

/* 目录项在挂载时已检查，0 号 inode 保留作未找到标记。 */
static uint32_t lookup(const struct ucfs *fs, const char *name)
{
    size_t slot = 0;
    uint32_t number;
    const char *entry;
    while ((entry = ucfs_next_entry(fs, &slot, &number))) {
        if (!memcmp(entry, name, strlen(name) + 1)) {
            return number;
        }
    }
    return 0;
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

bool ucfs_writable(const struct ucfs *fs)
{
    return fs->mounted && !fs->disk.read_only && fs->disk.write_sector && fs->disk.flush;
}

/* 数据已写入。按分配信息、inode、目录的顺序提交元数据，最后请求设备刷新。
 * 一旦提交中途失败，内存和磁盘可能不一致，必须重新挂载并校验。 */
static bool sync_metadata(struct ucfs *fs, bool new_entry)
{
    if (!ucfs_write_block(fs, BITMAP_BLOCK, fs->bitmap) ||
        !ucfs_write_block(fs, SUPER_BLOCK, fs->super) ||
        !ucfs_write_block(fs, INODE_BLOCK, fs->inodes) ||
        (new_entry && !ucfs_write_block(fs, ROOT_BLOCK, fs->root)) ||
        !fs->disk.flush(fs->disk.context)) {
        fs->mounted = false;
        return false;
    }
    return true;
}

bool ucfs_create(struct ucfs *fs, const char *name)
{
    if (!ucfs_writable(fs) || !valid_name(name) || lookup(fs, name)) {
        return false;
    }
    for (size_t i = 0; i < INODE_COUNT; ++i) {
        unsigned char *entry = fs->root + i * RECORD_SIZE;
        if (get_u32(entry + ENTRY_INODE)) {
            continue;
        }
        uint32_t number = ucfs_alloc_inode(fs);
        if (!number) {
            return false;
        }
        memset(entry, 0, RECORD_SIZE);
        put_u32(entry + ENTRY_INODE, number);
        memcpy(entry + ENTRY_NAME, name, strlen(name) + 1);
        if (!sync_metadata(fs, true)) {
            memset(entry, 0, RECORD_SIZE);
            ucfs_free_inode(fs, number);
            return false;
        }
        return true;
    }
    return false;
}

static size_t blocks_for(size_t size)
{
    return (size + BLOCK_SIZE - 1) / BLOCK_SIZE;
}

long ucfs_write(struct ucfs *fs, const char *name, size_t offset, const void *data, size_t size)
{
    if (!ucfs_writable(fs) || !valid_name(name) || (!data && size)) {
        return -1;
    }
    uint32_t number = lookup(fs, name);
    if (!number) {
        return -1;
    }
    unsigned char *inode = inode_at(fs, number);
    size_t length = get_u32(inode + INODE_SIZE);
    if (offset > length || size > MAX_FILE_SIZE - offset) {
        return -1;
    }
    if (!size) {
        return 0;
    }

    /* 先预留本次写入需要的全部空间，避免磁盘满时覆盖原文件的前半段。 */
    size_t end = offset + size;
    if (!ucfs_reserve(fs, inode, blocks_for(end))) {
        return -1;
    }
    const unsigned char *src = data;
    while (offset < end) {
        uint32_t b = direct_block(inode, offset / BLOCK_SIZE);
        size_t within = offset % BLOCK_SIZE;
        size_t chunk = BLOCK_SIZE - within;
        if (chunk > end - offset) {
            chunk = end - offset;
        }
        /* 部分覆盖时保留原有前缀和后缀，新分配的块已清零。 */
        if (chunk != BLOCK_SIZE && !read_block(fs, b, fs->scratch)) {
            goto rollback;
        }
        memcpy(fs->scratch + within, src, chunk);
        if (!ucfs_write_block(fs, b, fs->scratch)) {
            goto rollback;
        }
        offset += chunk;
        src += chunk;
    }
    if (end > length) {
        put_u32(inode + INODE_SIZE, end);
    }
    if (sync_metadata(fs, false)) {
        return (long)size;
    }

rollback:
    put_u32(inode + INODE_SIZE, length);
    ucfs_release_from(fs, inode, blocks_for(length));
    return -1;
}

long ucfs_size(const struct ucfs *fs, const char *name)
{
    if (!fs->mounted || !valid_name(name)) {
        return -1;
    }
    uint32_t number = lookup(fs, name);
    return number ? (long)get_u32(fs->inodes + (number - 1) * RECORD_SIZE + INODE_SIZE) : -1;
}
