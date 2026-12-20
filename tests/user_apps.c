#include <assert.h>
#include <elf.h>
#include <stdlib.h>
#include <string.h>
#include "../src/user_apps.h"
#include "../src/user_layout.h"

static void test_image(const struct user_app *app)
{
    struct user_image image;
    assert(user_app_parse(app, &image));

    /* 用宿主机的 ELF 类型独立核对入口和段信息。嵌入的文件可能未对齐。 */
    Elf64_Ehdr header;
    memcpy(&header, app->start, sizeof(header));
    assert(image.entry == header.e_entry && image.segment_count == 3);
    size_t offset = 0;
    size_t last = 0;
    Elf64_Phdr load = {0};
    size_t count = 0;
    for (size_t i = 0; i < header.e_phnum; ++i) {
        Elf64_Phdr ph;
        size_t pos = header.e_phoff + i * sizeof(ph);
        memcpy(&ph, app->start + pos, sizeof(ph));
        if (ph.p_type != PT_LOAD || ph.p_memsz == 0) {
            continue;
        }
        if (count == 0) {
            load = ph;
            offset = pos;
        }
        last = pos;
        assert(count < image.segment_count);
        const struct user_segment *seg = &image.segments[count++];
        assert(seg->data == app->start + ph.p_offset && seg->vaddr == ph.p_vaddr);
        assert(seg->filesz == ph.p_filesz && seg->memsz == ph.p_memsz);
        assert(seg->flags == ph.p_flags);
    }
    assert(count == image.segment_count && load.p_vaddr == USER_IMAGE_BASE);
    assert(image.segments[0].flags == (PF_R | PF_X));
    assert(image.segments[1].flags == PF_R);
    assert(image.segments[2].flags == (PF_R | PF_W));
    assert(image.segments[2].memsz > image.segments[2].filesz);

    /* 只修改副本。解析失败不能覆盖上一次成功的结果。 */
    size_t size = (uintptr_t)app->end - (uintptr_t)app->start;
    unsigned char *copy = malloc(size);
    assert(copy != NULL);
    memcpy(copy, app->start, size);
    struct user_app bad = {app->name, copy, copy + sizeof(header) - 1};
    assert(!user_app_parse(&bad, &image));
    bad.end = copy + load.p_offset + load.p_filesz - 1;
    assert(!user_app_parse(&bad, &image));
    bad.end = copy + size;

    Elf64_Ehdr invalid = header;
    invalid.e_phoff = UINT64_MAX;
    memcpy(copy, &invalid, sizeof(invalid));
    assert(!user_app_parse(&bad, &image));
    invalid = header;
    invalid.e_entry = load.p_vaddr + load.p_filesz;
    memcpy(copy, &invalid, sizeof(invalid));
    assert(!user_app_parse(&bad, &image));
    invalid.e_entry = image.segments[2].vaddr;
    memcpy(copy, &invalid, sizeof(invalid));
    assert(!user_app_parse(&bad, &image));
    memcpy(copy, &header, sizeof(header));

    Elf64_Phdr segment = load;
    segment.p_flags |= PF_W;
    memcpy(copy + offset, &segment, sizeof(segment));
    assert(!user_app_parse(&bad, &image));
    segment = load;
    segment.p_memsz = load.p_filesz - 1;
    memcpy(copy + offset, &segment, sizeof(segment));
    assert(!user_app_parse(&bad, &image));
    segment.p_memsz = USER_IMAGE_SIZE + 1;
    memcpy(copy + offset, &segment, sizeof(segment));
    assert(!user_app_parse(&bad, &image));

    segment = load;
    segment.p_align = 3;
    memcpy(copy + offset, &segment, sizeof(segment));
    assert(!user_app_parse(&bad, &image));
    segment = load;
    segment.p_memsz = UINT64_MAX;
    memcpy(copy + offset, &segment, sizeof(segment));
    assert(!user_app_parse(&bad, &image));

    /* 最后一个段损坏时，先前解析出的段也不能写入输出。 */
    memcpy(copy, app->start, size);
    memcpy(&segment, copy + last, sizeof(segment));
    assert(segment.p_type == PT_LOAD);
    segment.p_offset = UINT64_MAX;
    memcpy(copy + last, &segment, sizeof(segment));
    assert(!user_app_parse(&bad, &image));

    /* 构造两个页范围重叠的 PT_LOAD。 */
    header.e_phnum = 2;
    assert(header.e_phoff + 2 * sizeof(load) <= load.p_offset);
    memcpy(copy, &header, sizeof(header));
    memcpy(copy + header.e_phoff, &load, sizeof(load));
    memcpy(copy + header.e_phoff + sizeof(load), &load, sizeof(load));
    assert(!user_app_parse(&bad, &image));
    assert(image.entry == header.e_entry && image.segments[0].data == app->start + load.p_offset);
    assert(image.segment_count == 3 && image.segments[2].flags == (PF_R | PF_W));

    /* 单个可执行段仍能装载，末尾可以只有 BSS 的可写段。 */
    header.e_phnum = 1;
    memcpy(copy, &header, sizeof(header));
    assert(user_app_parse(&bad, &image) && image.segment_count == 1);
    header.e_phnum = 2;
    memcpy(copy, &header, sizeof(header));
    segment = (Elf64_Phdr){
        .p_type = PT_LOAD, .p_flags = PF_R | PF_W, .p_vaddr = USER_IMAGE_BASE + 0x8000,
        .p_filesz = 0, .p_memsz = 0x1000, .p_align = 0x1000,
    };
    memcpy(copy + header.e_phoff + sizeof(load), &segment, sizeof(segment));
    assert(user_app_parse(&bad, &image) && image.segment_count == 2);
    assert(image.segments[1].filesz == 0 && image.segments[1].memsz == 0x1000);
    free(copy);
}

int main(void)
{
    size_t count = 0;
    while (user_apps[count].name != NULL) {
        test_image(&user_apps[count++]);
    }
    assert(count == 2);
    return 0;
}
