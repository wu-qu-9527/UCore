#include "../src/ucfs.h"
#include "../src/user_apps.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static struct ucfs fs;
static unsigned char elf[MAX_FILE_SIZE], bytes[MAX_FILE_SIZE];

static bool sector(void *context, uint64_t index, void *data)
{
    FILE *f = context;
    return !fseek(f, index * SECTOR_SIZE, SEEK_SET) && fread(data, 1, SECTOR_SIZE, f) == SECTOR_SIZE;
}

static long read_file(const void *context, size_t offset, void *data, size_t size)
{
    return ucfs_read(&fs, context, offset, data, size);
}

int main(int argc, char **argv)
{
    assert(argc == 3);
    FILE *file = fopen(argv[1], "rb");
    FILE *disk = fopen(argv[2], "rb");
    assert(file && disk);
    size_t size = fread(elf, 1, sizeof(elf), file);
    fclose(file);
    struct block_device device = {.read_only = true, .context = disk, .read_sector = sector,
                                  .sectors = 16384};
    assert(ucfs_mount(&fs, device));
    struct user_image memory, stored;
    struct user_app app = {"hello", elf, elf + size};
    struct image_source source = {"hello", size, read_file};
    assert(user_app_parse(&app, &memory) && user_image_parse(&source, &stored));
    assert(memory.entry == stored.entry && memory.segment_count == stored.segment_count);
    for (size_t i = 0; i < memory.segment_count; ++i) {
        struct user_segment *a = &memory.segments[i], *b = &stored.segments[i];
        assert(a->flags == b->flags && a->vaddr == b->vaddr && a->memsz == b->memsz);
        assert(a->filesz == b->filesz && image_read(&source, b->offset, bytes, b->filesz));
        assert(!memcmp(elf + a->offset, bytes, b->filesz));
    }
    fclose(disk);
    return 0;
}
