#include "arch/riscv/sbi.h"
#include "arch/riscv/trap.h"
#include "kprintf.h"
#include "user_apps.h"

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

_Alignas(4096) unsigned char user_code[USER_CODE_SIZE];
_Alignas(4096) unsigned char user_stacks[USER_STACK_COUNT][USER_STACK_SIZE];

extern const unsigned char user_hello_elf_start[], user_hello_elf_end[];
extern const unsigned char user_sleep_elf_start[], user_sleep_elf_end[];
extern const unsigned char user_shutdown_elf_start[], user_shutdown_elf_end[];

static const struct {
    const char *name;
    const unsigned char *start;
    const unsigned char *end;
} apps[] = {
    {"hello", user_hello_elf_start, user_hello_elf_end},
    {"sleep", user_sleep_elf_start, user_sleep_elf_end},
    {"shutdown", user_shutdown_elf_start, user_shutdown_elf_end},
};

_Static_assert(sizeof(apps) / sizeof(apps[0]) == USER_STACK_COUNT,
               "Each user app must have its own stack");

static void copy_bytes(void *destination, const void *source, size_t size)
{
    unsigned char *out = destination;
    const unsigned char *in = source;

    for (size_t i = 0; i < size; ++i) {
        out[i] = in[i];
    }
}

static uintptr_t load_user_elf(const unsigned char *image, size_t size)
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

    copy_bytes(user_code, image + load.offset, load.filesz);
    for (size_t i = load.filesz; i < sizeof(user_code); ++i) {
        user_code[i] = 0;
    }
    /* The same user virtual window held the previous app's instructions. */
    asm volatile("fence.i" ::: "memory");
    return header.entry;
}

void user_apps_run(void)
{
    for (size_t i = 0; i < sizeof(apps) / sizeof(apps[0]); ++i) {
        size_t size = (uintptr_t)apps[i].end - (uintptr_t)apps[i].start;
        uintptr_t entry = load_user_elf(apps[i].start, size);
        if (entry == 0) {
            kprintf("Failed to load user ELF: %s\n", apps[i].name);
            sbi_shutdown();
            return;
        }
        for (size_t offset = 0; offset < USER_STACK_SIZE; ++offset) {
            user_stacks[i][offset] = 0;
        }
        uintptr_t stack_top = USER_STACK_BASE + (i + 1) * USER_STACK_SIZE;
        long status = user_run(entry, stack_top);
        kprintf("U-mode %s exited with status %ld\n", apps[i].name, status);
    }
}
