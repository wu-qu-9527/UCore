#include "../src/block.h"
#include "../src/memory.h"

static struct block_device disk;
static unsigned char data[512];

static bool check_marker(uint64_t sector, const char *name, unsigned char fill)
{
    size_t length = strlen(name);
    if (!disk.read_sector(disk.context, sector, data) || memcmp(data, name, length)) {
        return false;
    }
    for (size_t i = length; i < sizeof(data); ++i) {
        if (data[i] != fill) {
            return false;
        }
    }
    return true;
}

bool storage_probe(struct block_device device)
{
    disk = device;
    for (int i = 0; i < 5; ++i) {
        if (!check_marker(0, "UCORE-FIRST", 0x55) ||
            !check_marker(disk.sectors - 1, "UCORE-LAST", 0xaa)) {
            return false;
        }
    }
    if (disk.read_sector(disk.context, disk.sectors, data) ||
        disk.write_sector(disk.context, disk.sectors, data)) {
        return false;
    }
    uint64_t middle = disk.sectors / 2;
    if (disk.read_only) {
        return !disk.write_sector(disk.context, middle, data);
    }
    static unsigned char pattern[512];
    for (size_t i = 0; i < sizeof(pattern); ++i) {
        pattern[i] = (unsigned char)i;
    }
    return disk.write_sector(disk.context, middle, pattern) && disk.flush && disk.flush(disk.context) &&
           disk.read_sector(disk.context, middle, data) && !memcmp(data, pattern, sizeof(data));
}
