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
    ELF_SEGMENT_EXECUTE = 1,
    ELF_SEGMENT_READ = 4,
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

    struct elf_program_header load = {0};
    for (size_t i = 0; i < header.phnum; ++i) {
        memcpy(&segment, elf + header.phoff + i * sizeof(segment), sizeof(segment));
        if (segment.type == ELF_SEGMENT_RISCV_ATTRIBUTES) {
            continue;
        }
        if (segment.type != ELF_SEGMENT_LOAD || load.type != 0) {
            return false;
        }
        load = segment;
    }
    if (load.type != ELF_SEGMENT_LOAD ||
        load.flags != (ELF_SEGMENT_READ | ELF_SEGMENT_EXECUTE) ||
        load.vaddr != USER_CODE_BASE || load.memsz > USER_CODE_SIZE ||
        load.filesz > load.memsz || load.offset > size ||
        load.filesz > size - load.offset ||
        header.entry < load.vaddr || header.entry - load.vaddr >= load.filesz ||
        (header.entry & 1) != 0) {
        return false;
    }

    /* 所有偏移和长度都通过检查后，才向调用方提供指向段内容的指针。 */
    *image = (struct user_image){
        .entry = header.entry,
        .vaddr = load.vaddr,
        .data = elf + load.offset,
        .filesz = load.filesz,
        .memsz = load.memsz,
    };
    return true;
}
