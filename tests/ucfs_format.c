#include "../src/ucfs_format.h"
#include <assert.h>
#include <string.h>

int main(void)
{
    unsigned char record[RECORD_SIZE] = {0};
    assert(sizeof(record) == 64 && INODE_DIRECT + 4 * DIRECT_COUNT <= sizeof(record));
    assert(ENTRY_NAME + NAME_SIZE <= sizeof(record));
    put_u32(record + INODE_SIZE, 0x12345678);
    assert(!memcmp(record + 4, "\x78\x56\x34\x12", 4));
    assert(get_u32(record + INODE_SIZE) == 0x12345678);
    put_u32(record + SB_FREE_INODES, INODE_COUNT);
    assert(record[32] == 64 && get_u32(record + 32) == 64);
    uint64_t sector;
    assert(block_sector(0, 16384, &sector) && sector == 0);
    assert(block_sector(2047, 16384, &sector) && sector == 16376);
    assert(!block_sector(2047, 16383, &sector));
    assert(!block_sector(2048, 16384, &sector));
    assert(!block_sector(UINT64_MAX / 8 + 1, UINT64_MAX, &sector));
    return 0;
}
