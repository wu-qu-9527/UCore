#include "../src/ucfs.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static struct ucfs fs;
static unsigned char image[2048 * BLOCK_SIZE];
static uint64_t fail_read = UINT64_MAX;

static bool read_sector(void *context, uint64_t sector, void *data)
{
    assert(context == image && sector < sizeof(image) / SECTOR_SIZE);
    if (sector == fail_read) {
        return false;
    }
    memcpy(data, image + sector * SECTOR_SIZE, SECTOR_SIZE);
    return true;
}

static struct block_device disk = {
    .context = image, .sectors = sizeof(image) / SECTOR_SIZE,
    .read_sector = read_sector, .read_only = true,
};

static void test_mount(void)
{
    assert(!ucfs_mount(&fs, disk));
    assert(!fs.mounted);
}

static void corrupt_field(size_t offset, uint32_t value)
{
    uint32_t original = get_u32(image + offset);
    put_u32(image + offset, value);
    test_mount();
    put_u32(image + offset, original);
}

int main(int argc, char **argv)
{
    assert(argc == 2 || argc == 3);
    test_mount();
    FILE *file = fopen(argv[1], "rb");
    assert(file && fread(image, 1, sizeof(image), file) == sizeof(image));
    assert(fclose(file) == 0);
    assert(ucfs_mount(&fs, disk) && fs.mounted);
    corrupt_field(SB_VERSION, 2);
    corrupt_field(SB_ROOT, INODE_BLOCK);
    corrupt_field(SB_ROOT, 2048);
    corrupt_field(SB_BITMAP, ROOT_BLOCK);
    corrupt_field(SB_FREE_BLOCKS, 0);
    corrupt_field(BLOCK_SIZE, 14);
    --disk.sectors;
    test_mount();
    ++disk.sectors;
    fail_read = 31;
    test_mount();
    fail_read = UINT64_MAX;
    assert(ucfs_mount(&fs, disk));
    if (argc == 3) {
        assert(ucfs_size(&fs, "sample") == 4100 && ucfs_size(&fs, "empty") == 0);
        assert(!ucfs_writable(&fs) && ucfs_size(&fs, "missing") == -1);
        size_t slot = 0;
        uint32_t inode;
        assert(!strcmp(ucfs_next_entry(&fs, &slot, &inode), "sample") && inode == 1);
        assert(!strcmp(ucfs_next_entry(&fs, &slot, &inode), "empty") && inode == 2);
        assert(slot == INODE_COUNT && !ucfs_next_entry(&fs, &slot, &inode));
        unsigned char out[16];
        assert(ucfs_read(&fs, "empty", 0, out, sizeof(out)) == 0);
        assert(ucfs_read(&fs, "missing", 0, out, sizeof(out)) == -1);
        assert(ucfs_read(&fs, "sample", 4094, out, sizeof(out)) == 6);
        assert(!memcmp(out, "\xfe\xfftail", 6));
        assert(ucfs_read(&fs, "sample", 4096, out, 4) == 4 && !memcmp(out, "tail", 4));
        assert(ucfs_read(&fs, "sample", SIZE_MAX, out, 4) == 0);
        assert(ucfs_read(&fs, "sample", 4100, out, SIZE_MAX) == 0);
        fail_read = 56;
        assert(ucfs_read(&fs, "sample", 0, out, 1) == -1);
        fail_read = UINT64_MAX;
        corrupt_field(12288, 65);
        corrupt_field(12288 + ENTRY_NAME, '.');
        corrupt_field(12288 + ENTRY_NAME, 0x2e2e);
        corrupt_field(8192 + INODE_DIRECT, ROOT_BLOCK);
        corrupt_field(8192 + INODE_DIRECT, 2048);
        corrupt_field(8192 + INODE_DIRECT, 4);
        corrupt_field(8192 + INODE_SIZE, MAX_FILE_SIZE + 1);
    }
    return 0;
}
