#include "../src/ucfs_internal.h"
#include <assert.h>
#include <string.h>

static struct ucfs fs;
static unsigned char image[7 * BLOCK_SIZE];
static uint64_t fail_write = UINT64_MAX;

static bool read_sector(void *context, uint64_t sector, void *data)
{
    assert(context == image && sector < sizeof(image) / SECTOR_SIZE);
    memcpy(data, image + sector * SECTOR_SIZE, SECTOR_SIZE);
    return true;
}

static bool write_sector(void *context, uint64_t sector, const void *data)
{
    assert(context == image && sector < sizeof(image) / SECTOR_SIZE);
    if (sector == fail_write) {
        return false;
    }
    memcpy(image + sector * SECTOR_SIZE, data, SECTOR_SIZE);
    return true;
}

static struct block_device disk = {
    .context = image, .sectors = sizeof(image) / SECTOR_SIZE,
    .read_sector = read_sector, .write_sector = write_sector,
};

static void empty_disk(void)
{
    memset(image, 0, sizeof(image));
    memcpy(image, "UCFS", 4);
    put_u32(image + SB_VERSION, 1);
    put_u32(image + SB_BLOCKS, 7);
    put_u32(image + SB_BITMAP, 1);
    put_u32(image + SB_INODES, 2);
    put_u32(image + SB_ROOT, 3);
    put_u32(image + SB_DATA, 4);
    put_u32(image + SB_FREE_BLOCKS, 3);
    put_u32(image + SB_FREE_INODES, 64);
    image[BLOCK_SIZE] = 15;
    assert(ucfs_mount(&fs, disk));
}

static void test_alloc(void)
{
    empty_disk();
    assert(ucfs_alloc_inode(&fs) == 1);
    unsigned char *inode = inode_at(&fs, 1);
    assert(ucfs_reserve(&fs, inode, 1));
    fail_write = 50;
    assert(!ucfs_reserve(&fs, inode, 3));
    assert(get_u32(fs.super + SB_FREE_BLOCKS) == 2 && fs.bitmap[0] == 31);
    fail_write = UINT64_MAX;
    assert(!ucfs_reserve(&fs, inode, 4));
    assert(get_u32(fs.super + SB_FREE_BLOCKS) == 2 && !direct_block(inode, 1));
    assert(ucfs_reserve(&fs, inode, 3) && direct_block(inode, 2) == 6);
    assert(!get_u32(fs.super + SB_FREE_BLOCKS));
    memset(image + 4 * BLOCK_SIZE, 0xaa, 3 * BLOCK_SIZE);
    ucfs_free_inode(&fs, 1);
    assert(get_u32(fs.super + SB_FREE_BLOCKS) == 3 && get_u32(fs.super + SB_FREE_INODES) == 64);
    for (unsigned int i = 1; i <= 64; ++i) {
        assert(ucfs_alloc_inode(&fs) == i);
    }
    assert(!ucfs_alloc_inode(&fs));
    assert(ucfs_reserve(&fs, inode, 3));
    for (size_t i = 4 * BLOCK_SIZE; i < sizeof(image); ++i) {
        assert(image[i] == 0);
    }
}

int main(void)
{
    test_alloc();
    return 0;
}
