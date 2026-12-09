#include "fdt.h"
#include "../../memory.h"

#include <libfdt.h>

static bool string_is(const char *value, int length, const char *expected)
{
    size_t size = strlen(expected) + 1;
    return value != NULL && length >= (int)size && memcmp(value, expected, size) == 0;
}

static bool node_enabled(const void *dtb, int node)
{
    int length;
    const char *status = fdt_getprop(dtb, node, "status", &length);
    return length == -FDT_ERR_NOTFOUND || string_is(status, length, "okay") ||
           string_is(status, length, "ok");
}

static uint64_t read_cells(const fdt32_t *cells, uint32_t count)
{
    uint64_t value = fdt32_ld(cells);
    if (count == 2) {
        value = (value << 32) | fdt32_ld(cells + 1);
    }
    return value;
}

static bool visit_memory_ranges(const void *dtb, int node, uint32_t address_cells,
                                uint32_t size_cells, fdt_memory_visitor visit, uint64_t *total)
{
    if (address_cells == 0 || address_cells > 2 || size_cells == 0 || size_cells > 2) {
        return false;
    }
    uint32_t tuple_cells = address_cells + size_cells;
    int length;
    const fdt32_t *reg = fdt_getprop(dtb, node, "reg", &length);
    if (reg == NULL || length == 0 || length % (tuple_cells * sizeof(*reg)) != 0) {
        return false;
    }

    const fdt32_t *end = reg + length / sizeof(*reg);
    for (; reg < end; reg += tuple_cells) {
        uint64_t base = read_cells(reg, address_cells);
        uint64_t size = read_cells(reg + address_cells, size_cells);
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

static uint32_t root_cells(const void *dtb, const char *name, uint32_t default_cells)
{
    int length;
    const fdt32_t *cells = fdt_getprop(dtb, 0, name, &length);
    return length == sizeof(*cells) ? fdt32_ld(cells) : default_cells;
}

bool fdt_scan_memory(const void *dtb, fdt_memory_visitor visit, uint64_t *total_size)
{
    if (dtb == NULL || fdt_check_header(dtb) != 0 || fdt_version(dtb) < 17 ||
        fdt_check_full(dtb, fdt_totalsize(dtb)) != 0) {
        return false;
    }

    uint32_t address_cells = root_cells(dtb, "#address-cells", 2);
    uint32_t size_cells = root_cells(dtb, "#size-cells", 1);
    uint64_t total = 0;
    int node;
    fdt_for_each_subnode(node, dtb, 0) {
        int length;
        const char *type = fdt_getprop(dtb, node, "device_type", &length);
        if (string_is(type, length, "memory") && node_enabled(dtb, node) &&
            !visit_memory_ranges(dtb, node, address_cells, size_cells, visit, &total)) {
            return false;
        }
    }
    if (node != -FDT_ERR_NOTFOUND || total == 0) {
        return false;
    }
    *total_size = total;
    return true;
}
