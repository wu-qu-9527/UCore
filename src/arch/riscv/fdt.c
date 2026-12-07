#include <stddef.h>

#include "fdt.h"

enum {
    FDT_MAGIC = 0xd00dfeedu,
    FDT_HEADER_SIZE = 40,
    FDT_VERSION = 17,
    FDT_BEGIN_NODE = 1,
    FDT_END_NODE = 2,
    FDT_PROP = 3,
    FDT_NOP = 4,
    FDT_END = 9,
};

struct fdt_bytes {
    const uint8_t *data;
    size_t size;
};

static uint32_t read_be32(const uint8_t *bytes)
{
    return ((uint32_t)bytes[0] << 24) | ((uint32_t)bytes[1] << 16) |
           ((uint32_t)bytes[2] << 8) | bytes[3];
}

static const uint8_t *take_bytes(struct fdt_bytes *block, size_t size)
{
    if (size > block->size) {
        return NULL;
    }
    const uint8_t *data = block->data;
    block->data += size;
    block->size -= size;
    return data;
}

static size_t padded_size(size_t size)
{
    return (size + 3) & ~(size_t)3;
}

static bool string_is(struct fdt_bytes bytes, const char *text)
{
    while (bytes.size != 0 && *bytes.data == (uint8_t)*text) {
        if (*text == '\0') {
            return true;
        }
        ++bytes.data;
        --bytes.size;
        ++text;
    }
    return false;
}

static bool fdt_block(const uint8_t *dtb, size_t total_size, size_t offset,
                      size_t size, struct fdt_bytes *block)
{
    if (offset < FDT_HEADER_SIZE || offset > total_size || size > total_size - offset) {
        return false;
    }
    *block = (struct fdt_bytes){dtb + offset, size};
    return true;
}

static uint64_t read_cells(const uint8_t *cells, uint32_t count)
{
    uint64_t value = read_be32(cells);
    if (count == 2) {
        value = (value << 32) | read_be32(cells + 4);
    }
    return value;
}

static bool visit_memory_ranges(struct fdt_bytes reg, uint32_t address_cells,
                                uint32_t size_cells, fdt_memory_visitor visit,
                                uint64_t *total)
{
    if (address_cells == 0 || address_cells > 2 || size_cells == 0 || size_cells > 2) {
        return false;
    }
    size_t address_bytes = address_cells * 4;
    size_t tuple_bytes = address_bytes + size_cells * 4;
    if (reg.size == 0 || reg.size % tuple_bytes != 0) {
        return false;
    }

    for (size_t offset = 0; offset < reg.size; offset += tuple_bytes) {
        const uint8_t *tuple = reg.data + offset;
        uint64_t base = read_cells(tuple, address_cells);
        uint64_t size = read_cells(tuple + address_bytes, size_cells);
        if (size == 0) {
            continue;
        }
        if (size > UINT64_MAX - base || size > UINT64_MAX - *total) {
            return false;
        }
        *total += size;
        visit(base, size);
    }
    return true;
}

bool fdt_scan_memory(const void *blob, fdt_memory_visitor visit, uint64_t *total_size)
{
    const uint8_t *dtb = blob;
    if (dtb == NULL || read_be32(dtb) != FDT_MAGIC) {
        return false;
    }
    size_t blob_size = read_be32(dtb + 4);
    if (blob_size < FDT_HEADER_SIZE || read_be32(dtb + 20) < FDT_VERSION ||
        read_be32(dtb + 24) > FDT_VERSION) {
        return false;
    }

    struct fdt_bytes structure;
    struct fdt_bytes strings;
    if (!fdt_block(dtb, blob_size, read_be32(dtb + 8), read_be32(dtb + 36), &structure) ||
        !fdt_block(dtb, blob_size, read_be32(dtb + 12), read_be32(dtb + 32), &strings)) {
        return false;
    }

    uint32_t address_cells = 2;
    uint32_t size_cells = 1;
    size_t depth = 0;
    bool have_root = false;
    bool is_memory = false;
    bool enabled = true;
    struct fdt_bytes reg = {0};
    uint64_t total = 0;

    /* A memory node is a child of the root and uses the root's cell widths. */
    const uint8_t *token;
    while ((token = take_bytes(&structure, 4)) != NULL) {
        switch (read_be32(token)) {
        case FDT_BEGIN_NODE: {
            size_t length = 0;
            while (length < structure.size && structure.data[length] != '\0') {
                ++length;
            }
            if (length == structure.size ||
                (depth == 0 && (have_root || length != 0)) ||
                take_bytes(&structure, padded_size(length + 1)) == NULL) {
                return false;
            }
            have_root = true;
            if (++depth == 2) {
                is_memory = false;
                enabled = true;
                reg = (struct fdt_bytes){0};
            }
            break;
        }
        case FDT_END_NODE:
            if (depth == 0 || (depth == 2 && is_memory && enabled &&
                !visit_memory_ranges(reg, address_cells, size_cells, visit, &total))) {
                return false;
            }
            --depth;
            break;
        case FDT_PROP: {
            const uint8_t *header = take_bytes(&structure, 8);
            if (depth == 0 || header == NULL) {
                return false;
            }
            size_t length = read_be32(header);
            size_t name_offset = read_be32(header + 4);
            const uint8_t *data = take_bytes(&structure, padded_size(length));
            if (name_offset >= strings.size || data == NULL) {
                return false;
            }
            struct fdt_bytes name = {strings.data + name_offset, strings.size - name_offset};
            struct fdt_bytes value = {data, length};
            if (depth == 1 && string_is(name, "#address-cells") && length == 4) {
                address_cells = read_be32(data);
            } else if (depth == 1 && string_is(name, "#size-cells") && length == 4) {
                size_cells = read_be32(data);
            } else if (depth == 2 && string_is(name, "device_type")) {
                is_memory = string_is(value, "memory");
            } else if (depth == 2 && string_is(name, "status")) {
                enabled = string_is(value, "okay") || string_is(value, "ok");
            } else if (depth == 2 && string_is(name, "reg")) {
                reg = value;
            }
            break;
        }
        case FDT_NOP:
            break;
        case FDT_END:
            if (depth != 0 || total == 0) {
                return false;
            }
            *total_size = total;
            return true;
        default:
            return false;
        }
    }
    return false;
}
