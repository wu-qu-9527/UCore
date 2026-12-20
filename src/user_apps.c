#include "align.h"
#include "arch/riscv/sv39.h"
#include "memory.h"
#include "user_apps.h"
#include "user_layout.h"

#include "elf.h"

#include <stddef.h>
#include <stdint.h>

enum {
    ELF_SEGMENT_RISCV_ATTRIBUTES = 0x70000003,
};

_Static_assert(sizeof(Elf64_Ehdr) == 64, "Invalid ELF64 header layout");
_Static_assert(sizeof(Elf64_Phdr) == 56, "Invalid ELF64 program header layout");

#ifdef USER_TEST
extern const unsigned char user_test_a_elf_start[], user_test_a_elf_end[];
extern const unsigned char user_test_b_elf_start[], user_test_b_elf_end[];
#endif

#ifdef INITIAL_APP
#define STRINGIFY_VALUE(x) #x
#define STRINGIFY(x) STRINGIFY_VALUE(x)
extern const unsigned char initial_start[], initial_end[];
#endif

/* 只有原有的双程序测试内核允许按名称执行内嵌映像。 */
#ifdef USER_TEST
const bool embedded_exec = true;
#else
const bool embedded_exec = false;
#endif

const struct user_app user_apps[] = {
#ifdef INITIAL_APP
    {STRINGIFY(INITIAL_APP), initial_start, initial_end},
#endif
#ifdef USER_TEST
    {"test_a", user_test_a_elf_start, user_test_a_elf_end},
    {"test_b", user_test_b_elf_start, user_test_b_elf_end},
#endif
    {0}, /* 默认内核只有结束标记。 */
};

static long read_embedded(const void *context, size_t offset, void *data, size_t size)
{
    memcpy(data, (const unsigned char *)context + offset, size);
    return (long)size;
}

bool user_app_parse(const struct user_app *app, struct user_image *image)
{
    const unsigned char *elf = app->start;
    if ((uintptr_t)app->end < (uintptr_t)elf) {
        return false;
    }
    struct image_source source = {elf, (uintptr_t)app->end - (uintptr_t)elf, read_embedded};
    return user_image_parse(&source, image);
}

bool user_image_parse(const struct image_source *source, struct user_image *image)
{
    size_t size = source->size;
    Elf64_Ehdr header;
    Elf64_Phdr segment;

    if (!image_read(source, 0, &header, sizeof(header))) {
        return false;
    }
    if (memcmp(header.e_ident, ELFMAG, SELFMAG) != 0 ||
        header.e_ident[EI_CLASS] != ELFCLASS64 || header.e_ident[EI_DATA] != ELFDATA2LSB ||
        header.e_ident[EI_VERSION] != EV_CURRENT || header.e_version != EV_CURRENT ||
        header.e_type != ET_EXEC || header.e_machine != EM_RISCV ||
        header.e_ehsize != sizeof(header) || header.e_phentsize != sizeof(segment) ||
        header.e_phoff < sizeof(header) || header.e_phoff > size ||
        header.e_phnum > (size - header.e_phoff) / sizeof(segment)) {
        return false;
    }

    struct user_image parsed = {.source = *source, .entry = header.e_entry};
    uintptr_t next_page = USER_IMAGE_BASE;
    bool executable_entry = false;
    for (size_t i = 0; i < header.e_phnum; ++i) {
        size_t offset = header.e_phoff + i * sizeof(segment);
        if (!image_read(source, offset, &segment, sizeof(segment))) {
            return false;
        }
        if (segment.p_type == ELF_SEGMENT_RISCV_ATTRIBUTES) {
            continue;
        }
        if (segment.p_type != PT_LOAD || segment.p_filesz > segment.p_memsz ||
            segment.p_offset > size || segment.p_filesz > size - segment.p_offset) {
            return false;
        }
        /* 链接器可能为没有内容的输出段保留空 PT_LOAD。 */
        if (segment.p_memsz == 0) {
            continue;
        }

        /* 按虚拟地址升序装载，各段独占整页，禁止同时可写和可执行。 */
        if (parsed.segment_count == USER_MAX_SEGMENTS ||
            segment.p_vaddr < next_page || segment.p_vaddr >= USER_IMAGE_BASE + USER_IMAGE_SIZE ||
            segment.p_memsz > USER_IMAGE_BASE + USER_IMAGE_SIZE - segment.p_vaddr ||
            !is_aligned(segment.p_vaddr, SV39_PAGE_SIZE) ||
            (segment.p_flags != PF_R && segment.p_flags != (PF_R | PF_X) &&
             segment.p_flags != (PF_R | PF_W))) {
            return false;
        }
        if (segment.p_align > 1 &&
            ((segment.p_align & (segment.p_align - 1)) != 0 ||
             segment.p_vaddr % segment.p_align != segment.p_offset % segment.p_align)) {
            return false;
        }
        next_page = align_up(segment.p_vaddr + segment.p_memsz, SV39_PAGE_SIZE);
        if ((segment.p_flags & PF_X) && header.e_entry >= segment.p_vaddr &&
            header.e_entry - segment.p_vaddr < segment.p_filesz) {
            executable_entry = true;
        }
        parsed.segments[parsed.segment_count++] = (struct user_segment){
            .vaddr = segment.p_vaddr,
            .offset = segment.p_offset,
            .filesz = segment.p_filesz,
            .memsz = segment.p_memsz,
            .flags = segment.p_flags,
        };
    }
    if (!executable_entry || (header.e_entry & 1) != 0) {
        return false;
    }
    *image = parsed;
    return true;
}
