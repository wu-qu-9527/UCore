#include "../src/ucfs_internal.h"
#include <assert.h>
#include <string.h>
#include <stdio.h>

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

static bool fail_flush;
static unsigned int flushes;

static bool flush(void *context)
{
    assert(context == image);
    ++flushes;
    return !fail_flush;
}

static struct block_device disk = {
    .context = image, .sectors = sizeof(image) / SECTOR_SIZE,
    .read_sector = read_sector, .write_sector = write_sector, .flush = flush,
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

static void test_write(void)
{
    empty_disk();
    static unsigned char data[4 * BLOCK_SIZE];
    static unsigned char out[sizeof(data)];
    for (size_t i = 0; i < sizeof(data); ++i) {
        data[i] = (unsigned char)i;
    }
    fs.disk.read_only = true;
    assert(!ucfs_create(&fs, "file"));
    fs.disk.read_only = false;
    fs.disk.flush = NULL;
    assert(!ucfs_create(&fs, "file"));
    fs.disk.flush = flush;
    assert(!ucfs_create(&fs, "") && !ucfs_create(&fs, "a/b"));
    assert(!ucfs_create(&fs, "01234567890123456789012345678901"));
    assert(ucfs_create(&fs, "file") && !ucfs_create(&fs, "file"));
    assert(ucfs_write(&fs, "file", 1, data, 1) == -1);
    assert(ucfs_write(&fs, "file", 0, data, SIZE_MAX) == -1);
    size_t len = BLOCK_SIZE + 9;
    assert(ucfs_write(&fs, "file", 0, data, len) == (long)len);
    assert(ucfs_write(&fs, "file", BLOCK_SIZE - 2, "ABCD", 4) == 4);
    memcpy(data + BLOCK_SIZE - 2, "ABCD", 4);
    assert(ucfs_write(&fs, "file", len, "x", 1) == 1);
    data[len++] = 'x';
    assert(flushes == 4 && ucfs_mount(&fs, disk));
    assert(ucfs_write(&fs, "file", 0, data, sizeof(data)) == -1);
    assert(get_u32(fs.super + SB_FREE_BLOCKS) == 1);
    assert(ucfs_read(&fs, "file", 0, out, sizeof(out)) == (long)len);
    assert(!memcmp(out, data, len));
    for (unsigned int i = 1; i < INODE_COUNT; ++i) {
        char name[16];
        snprintf(name, sizeof(name), "file%u", i);
        assert(ucfs_create(&fs, name));
    }
    assert(!ucfs_create(&fs, "overflow"));
    assert(ucfs_mount(&fs, disk));
}

static void test_errors(void)
{
    empty_disk();
    assert(ucfs_create(&fs, "file"));
    assert(ucfs_write(&fs, "file", 0, "abc", 3) == 3);
    fail_write = FIRST_DATA * SECTORS_PER_BLOCK;
    assert(ucfs_write(&fs, "file", 0, "x", 1) == -1);
    fail_write = INODE_BLOCK * SECTORS_PER_BLOCK;
    assert(ucfs_write(&fs, "file", 0, "x", 1) == -1 && !fs.mounted);
    fail_write = UINT64_MAX;
    assert(ucfs_mount(&fs, disk));
    fail_flush = true;
    assert(ucfs_write(&fs, "file", 0, "y", 1) == -1 && !fs.mounted);
    assert(!ucfs_create(&fs, "other"));
    empty_disk();
    assert(!ucfs_create(&fs, "file") && !fs.mounted);
    assert(get_u32(fs.super + SB_FREE_INODES) == INODE_COUNT);
}

int main(void)
{
    test_alloc();
    test_write();
    test_errors();
    return 0;
}
