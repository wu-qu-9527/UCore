#include "../src/ucfs_format.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned char super[BLOCK_SIZE];
static unsigned char bitmap[BLOCK_SIZE];

int main(int argc, char **argv)
{
    char *end;
    unsigned long blocks = argc == 3 ? strtoul(argv[2], &end, 10) : 0;
    if (blocks <= FIRST_DATA || blocks > MAX_BLOCKS || *end != '\0') {
        fprintf(stderr, "Usage: mkfs NEW_IMAGE BLOCKS (5..32768)\n");
        return 1;
    }
    memcpy(super + SB_MAGIC, "UCFS", 4);
    put_u32(super + SB_VERSION, UCFS_VERSION);
    put_u32(super + SB_BLOCKS, blocks);
    put_u32(super + SB_BITMAP, BITMAP_BLOCK);
    put_u32(super + SB_INODES, INODE_BLOCK);
    put_u32(super + SB_ROOT, ROOT_BLOCK);
    put_u32(super + SB_DATA, FIRST_DATA);
    put_u32(super + SB_FREE_BLOCKS, blocks - FIRST_DATA);
    put_u32(super + SB_FREE_INODES, INODE_COUNT);
    for (unsigned int i = 0; i < FIRST_DATA; ++i) {
        bitmap[i / 8] |= 1u << (i % 8);
    }

    /* 独占创建，绝不截断已有文件。稀疏区读回全零，包括 inode 表与根目录。 */
    FILE *image = fopen(argv[1], "wbx");
    if (!image) {
        perror(argv[1]);
        return 1;
    }
    bool ok = fwrite(super, 1, BLOCK_SIZE, image) == BLOCK_SIZE &&
              fwrite(bitmap, 1, BLOCK_SIZE, image) == BLOCK_SIZE &&
              fseek(image, (long)(blocks * BLOCK_SIZE - 1), SEEK_SET) == 0 &&
              fputc(0, image) != EOF;
    if (fclose(image) != 0 || !ok) {
        fprintf(stderr, "Could not finish image %s\n", argv[1]);
        return 1;
    }
    return 0;
}
