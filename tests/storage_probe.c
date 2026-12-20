#include "../src/virtio_mmio.h"
#include "../src/memory.h"

static unsigned char data[512];

static bool check_marker(uint64_t sector, const char *name, unsigned char fill)
{
    size_t length = strlen(name);
    if (!virtio_read_sector(sector, data) || memcmp(data, name, length)) {
        return false;
    }
    for (size_t i = length; i < sizeof(data); ++i) {
        if (data[i] != fill) {
            return false;
        }
    }
    return true;
}

bool storage_probe(const struct virtio_block_info *info)
{
    for (int i = 0; i < 5; ++i) {
        if (!check_marker(0, "UCORE-FIRST", 0x55) ||
            !check_marker(info->sectors - 1, "UCORE-LAST", 0xaa)) {
            return false;
        }
    }
    return !virtio_read_sector(info->sectors, data);
}
