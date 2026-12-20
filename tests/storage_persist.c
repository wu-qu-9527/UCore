#include "../src/ucfs.h"
#include "../src/kprintf.h"

static struct ucfs fs;
static const char name[] = "persistence.bin";
enum { LENGTH = BLOCK_SIZE + 977 };
static unsigned char data[LENGTH + 1];

static unsigned char pattern(size_t offset)
{
    return (unsigned char)(offset * 37 + offset / 256);
}

bool storage_probe(struct block_device disk)
{
    if (!ucfs_mount(&fs, disk)) {
        return false;
    }
#ifdef PERSIST_WRITE
    for (size_t i = 0; i < LENGTH; ++i) {
        data[i] = pattern(i);
    }
    if (disk.read_only || !ucfs_create(&fs, name) ||
        ucfs_write(&fs, name, 0, data, LENGTH) != LENGTH) {
        return false;
    }
    kprintf("UCFS wrote %s bytes=%u\n", name, (unsigned int)LENGTH);
#elif defined(PERSIST_READ)
    /* 多请求一个字节，文件过长和过短都应失败。 */
    if (!disk.read_only || ucfs_read(&fs, name, 0, data, sizeof(data)) != LENGTH) {
        return false;
    }
    for (size_t i = 0; i < LENGTH; ++i) {
        if (data[i] != pattern(i)) {
            return false;
        }
    }
    kprintf("UCFS verified %s bytes=%u\n", name, (unsigned int)LENGTH);
#else
#error Select a persistence probe
#endif
    return true;
}
