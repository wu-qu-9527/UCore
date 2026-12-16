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
    assert(image.entry == header.e_entry && image.vaddr == USER_CODE_BASE);
    size_t offset = header.e_phoff;
    Elf64_Phdr load;
    for (size_t i = 0; i < header.e_phnum; ++i) {
        memcpy(&load, app->start + offset, sizeof(load));
        if (load.p_type == PT_LOAD) {
            break;
        }
        offset += sizeof(load);
    }
    assert(offset < header.e_phoff + header.e_phnum * sizeof(load));
    assert(image.data == app->start + load.p_offset && image.vaddr == load.p_vaddr);
    assert(image.filesz == load.p_filesz && image.memsz == load.p_memsz);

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
    memcpy(copy, &header, sizeof(header));

    Elf64_Phdr segment = load;
    segment.p_flags |= PF_W;
    memcpy(copy + offset, &segment, sizeof(segment));
    assert(!user_app_parse(&bad, &image));
    segment = load;
    segment.p_memsz = load.p_filesz - 1;
    memcpy(copy + offset, &segment, sizeof(segment));
    assert(!user_app_parse(&bad, &image));
    segment.p_memsz = USER_CODE_SIZE + 1;
    memcpy(copy + offset, &segment, sizeof(segment));
    assert(!user_app_parse(&bad, &image));

    /* 构造两个 PT_LOAD，避免依赖链接器是否输出 RISC-V 属性段。 */
    header.e_phnum = 2;
    assert(header.e_phoff + 2 * sizeof(load) <= load.p_offset);
    memcpy(copy, &header, sizeof(header));
    memcpy(copy + header.e_phoff, &load, sizeof(load));
    memcpy(copy + header.e_phoff + sizeof(load), &load, sizeof(load));
    assert(!user_app_parse(&bad, &image));
    assert(image.entry == header.e_entry && image.data == app->start + load.p_offset);
    free(copy);
}

int main(void)
{
    for (size_t i = 0; i < USER_TASK_COUNT; ++i) {
        test_image(&user_apps[i]);
    }
    return 0;
}
