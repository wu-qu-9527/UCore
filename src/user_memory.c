#include "user_memory.h"

#include "address_space.h"
#include "arch/riscv/sv39.h"
#include "memory.h"

static bool user_chunk(const struct address_space *space, uintptr_t address, size_t remaining,
                       unsigned int required, uintptr_t *physical_address, size_t *bytes)
{
    unsigned int flags;
    if (!sv39_translate(space->root, address, physical_address, &flags) ||
        (flags & (PTE_USER | required)) != (PTE_USER | required)) {
        return false;
    }

    size_t chunk = SV39_PAGE_SIZE - (address & (SV39_PAGE_SIZE - 1));
    *bytes = chunk < remaining ? chunk : remaining;
    return true;
}

static bool valid_user_range(const struct address_space *space, uintptr_t address, size_t size,
                             unsigned int required)
{
    if (space == NULL || space->root == 0 || size - 1 > UINTPTR_MAX - address) {
        return false;
    }

    for (size_t offset = 0; offset < size;) {
        uintptr_t physical_address;
        size_t bytes;
        if (!user_chunk(space, address + offset, size - offset, required,
                        &physical_address, &bytes)) {
            return false;
        }
        offset += bytes;
    }
    return true;
}

bool copy_from_user(const struct address_space *space, void *destination,
                    uintptr_t source, size_t size)
{
    if (size == 0) {
        return true;
    }
    if (destination == NULL || !valid_user_range(space, source, size, PTE_READ)) {
        return false;
    }

    for (size_t offset = 0; offset < size;) {
        uintptr_t physical_address;
        size_t bytes;
        if (!user_chunk(space, source + offset, size - offset, PTE_READ,
                        &physical_address, &bytes)) {
            return false;
        }
        memcpy((unsigned char *)destination + offset, (const void *)physical_address, bytes);
        offset += bytes;
    }
    return true;
}

bool copy_to_user(const struct address_space *space, uintptr_t destination,
                  const void *source, size_t size)
{
    if (size == 0) {
        return true;
    }
    if (source == NULL || !valid_user_range(space, destination, size, PTE_WRITE)) {
        return false;
    }

    for (size_t offset = 0; offset < size;) {
        uintptr_t physical_address;
        size_t bytes;
        if (!user_chunk(space, destination + offset, size - offset, PTE_WRITE,
                        &physical_address, &bytes)) {
            return false;
        }
        memcpy((void *)physical_address, (const unsigned char *)source + offset, bytes);
        offset += bytes;
    }
    return true;
}
