#include "kprintf.h"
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

static void copy_bytes(void *destination, const void *source, size_t size)
{
    unsigned char *out = destination;
    const unsigned char *in = source;

    for (size_t i = 0; i < size; ++i) {
        out[i] = in[i];
    }
}

static uintptr_t load_user_elf(const unsigned char *image, size_t size, unsigned char *code)
{
    struct elf_header header;
    struct elf_program_header segment;

    if (size < sizeof(header)) {
        return 0;
    }
    copy_bytes(&header, image, sizeof(header));
    if (header.ident[0] != 0x7f || header.ident[1] != 'E' ||
        header.ident[2] != 'L' || header.ident[3] != 'F' ||
        header.ident[4] != ELF_CLASS_64 || header.ident[5] != ELF_DATA_LITTLE_ENDIAN ||
        header.ident[6] != ELF_VERSION_CURRENT || header.version != ELF_VERSION_CURRENT ||
        header.type != ELF_TYPE_EXEC || header.machine != ELF_MACHINE_RISCV ||
        header.ehsize != sizeof(header) || header.phentsize != sizeof(segment) ||
        header.phoff < sizeof(header) || header.phoff > size ||
        header.phnum > (size - header.phoff) / sizeof(segment)) {
        return 0;
    }

    struct elf_program_header load = {0};
    for (size_t i = 0; i < header.phnum; ++i) {
        copy_bytes(&segment, image + header.phoff + i * sizeof(segment), sizeof(segment));
        if (segment.type == ELF_SEGMENT_RISCV_ATTRIBUTES) {
            continue;
        }
        if (segment.type != ELF_SEGMENT_LOAD || load.type != 0) {
            return 0;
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
        return 0;
    }

    copy_bytes(code, image + load.offset, load.filesz);
    for (size_t i = load.filesz; i < USER_CODE_SIZE; ++i) {
        code[i] = 0;
    }
    /* Make the loaded instructions visible to later instruction fetches on this hart. */
    asm volatile("fence.i" ::: "memory");
    return header.entry;
}

uintptr_t user_app_load(const struct user_app *app, unsigned char *code)
{
    size_t size = (uintptr_t)app->end - (uintptr_t)app->start;
    uintptr_t entry = load_user_elf(app->start, size, code);
    if (entry != 0) {
        kprintf("Loaded user ELF: %s\n", app->name);
    }
    return entry;
}
