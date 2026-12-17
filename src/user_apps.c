#include "align.h"
#include "arch/riscv/sv39.h"
#include "memory.h"
#include "user_apps.h"
#include "user_layout.h"

#include <stddef.h>
#include <stdint.h>

enum {
    ELF_CLASS_64 = 2,
    ELF_DATA_LITTLE_ENDIAN = 1,
    ELF_VERSION_CURRENT = 1,
    ELF_TYPE_EXEC = 2,
    ELF_MACHINE_RISCV = 243,
    ELF_SEGMENT_LOAD = 1,
    ELF_SEGMENT_RISCV_ATTRIBUTES = 0x70000003,
};

struct elf_header {
    unsigned char ident[16];
    uint16_t type;
    uint16_t machine;
    uint32_t version;
    uint64_t entry;
    uint64_t phoff;
    uint64_t shoff;
    uint32_t flags;
    uint16_t ehsize;
    uint16_t phentsize;
    uint16_t phnum;
    uint16_t shentsize;
    uint16_t shnum;
    uint16_t shstrndx;
};

struct elf_program_header {
    uint32_t type;
    uint32_t flags;
    uint64_t offset;
    uint64_t vaddr;
    uint64_t paddr;
    uint64_t filesz;
    uint64_t memsz;
    uint64_t align;
};

_Static_assert(sizeof(struct elf_header) == 64, "Invalid ELF64 header layout");
_Static_assert(sizeof(struct elf_program_header) == 56, "Invalid ELF64 program header layout");

extern const unsigned char user_print_a_elf_start[], user_print_a_elf_end[];
extern const unsigned char user_print_b_elf_start[], user_print_b_elf_end[];

const struct user_app user_apps[] = {
    {"print_a", user_print_a_elf_start, user_print_a_elf_end},
    {"print_b", user_print_b_elf_start, user_print_b_elf_end},
};

_Static_assert(sizeof(user_apps) / sizeof(user_apps[0]) == USER_TASK_COUNT,
               "Each user app must have its own task slot");

bool user_app_parse(const struct user_app *app, struct user_image *image)
{
    const unsigned char *elf = app->start;
    if ((uintptr_t)app->end < (uintptr_t)elf) {
        return false;
    }
    size_t size = (uintptr_t)app->end - (uintptr_t)elf;
    static const unsigned char elf_magic[] = {0x7f, 'E', 'L', 'F'};
    struct elf_header header;
    struct elf_program_header segment;

    if (size < sizeof(header)) {
        return false;
    }
    memcpy(&header, elf, sizeof(header));
    if (memcmp(header.ident, elf_magic, sizeof(elf_magic)) != 0 ||
        header.ident[4] != ELF_CLASS_64 || header.ident[5] != ELF_DATA_LITTLE_ENDIAN ||
        header.ident[6] != ELF_VERSION_CURRENT || header.version != ELF_VERSION_CURRENT ||
        header.type != ELF_TYPE_EXEC || header.machine != ELF_MACHINE_RISCV ||
        header.ehsize != sizeof(header) || header.phentsize != sizeof(segment) ||
        header.phoff < sizeof(header) || header.phoff > size ||
        header.phnum > (size - header.phoff) / sizeof(segment)) {
        return false;
    }

    struct user_image parsed = {.entry = header.entry};
    uintptr_t next_page = USER_IMAGE_BASE;
    bool executable_entry = false;
    for (size_t i = 0; i < header.phnum; ++i) {
        memcpy(&segment, elf + header.phoff + i * sizeof(segment), sizeof(segment));
        if (segment.type == ELF_SEGMENT_RISCV_ATTRIBUTES) {
            continue;
        }
        if (segment.type != ELF_SEGMENT_LOAD || segment.filesz > segment.memsz ||
            segment.offset > size || segment.filesz > size - segment.offset) {
            return false;
        }
        /* 链接器可能为没有内容的输出段保留空 PT_LOAD。 */
        if (segment.memsz == 0) {
            continue;
        }

        /* 按虚拟地址升序装载，各段独占整页，禁止同时可写和可执行。 */
        if (parsed.segment_count == USER_MAX_SEGMENTS ||
            segment.vaddr < next_page || segment.vaddr >= USER_IMAGE_BASE + USER_IMAGE_SIZE ||
            segment.memsz > USER_IMAGE_BASE + USER_IMAGE_SIZE - segment.vaddr ||
            !is_aligned(segment.vaddr, SV39_PAGE_SIZE) ||
            (segment.flags != USER_READ && segment.flags != (USER_READ | USER_EXECUTE) &&
             segment.flags != (USER_READ | USER_WRITE))) {
            return false;
        }
        if (segment.align > 1 &&
            ((segment.align & (segment.align - 1)) != 0 ||
             segment.vaddr % segment.align != segment.offset % segment.align)) {
            return false;
        }
        next_page = align_up(segment.vaddr + segment.memsz, SV39_PAGE_SIZE);
        if ((segment.flags & USER_EXECUTE) && header.entry >= segment.vaddr &&
            header.entry - segment.vaddr < segment.filesz) {
            executable_entry = true;
        }
        parsed.segments[parsed.segment_count++] = (struct user_segment){
            .vaddr = segment.vaddr,
            .data = elf + segment.offset,
            .filesz = segment.filesz,
            .memsz = segment.memsz,
            .flags = segment.flags,
        };
    }
    if (!executable_entry || (header.entry & 1) != 0) {
        return false;
    }
    *image = parsed;
    return true;
}
