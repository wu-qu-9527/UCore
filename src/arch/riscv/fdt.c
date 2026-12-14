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

static bool visit_ranges(const void *dtb, int node, uint32_t address_cells, uint32_t size_cells,
                         fdt_memory_visitor visit, void *context, uint64_t *total)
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
        if (size > UINT64_MAX - base || size > UINT64_MAX - *total ||
            !visit(base, size, context)) {
            return false;
        }
        *total += size;
    }
    return true;
}

static bool visit_reservation_map(const void *dtb, fdt_memory_visitor reserve, void *context)
{
    uint32_t start = fdt_off_mem_rsvmap(dtb);
    uint32_t end = fdt_off_dt_struct(dtb);
    if (start >= end) {
        return false;
    }
    int entries = (end - start) / sizeof(struct fdt_reserve_entry);
    for (int i = 0; i < entries; ++i) {
        uint64_t base, size;
        if (fdt_get_mem_rsv(dtb, i, &base, &size) != 0) {
            return false;
        }
        if (base == 0 && size == 0) {
            return true;
        }
        if (size > UINT64_MAX - base || (size != 0 && !reserve(base, size, context))) {
            return false;
        }
    }
    return false;
}

static uint32_t root_cells(const void *dtb, const char *name, uint32_t default_cells)
{
    int length;
    const fdt32_t *cells = fdt_getprop(dtb, 0, name, &length);
    return length == sizeof(*cells) ? fdt32_ld(cells) : default_cells;
}

static bool reserved_cells_match(const void *dtb, int node, const char *name, uint32_t expected)
{
    int length;
    const fdt32_t *cells = fdt_getprop(dtb, node, name, &length);
    return length == -FDT_ERR_NOTFOUND || (length == sizeof(*cells) && fdt32_ld(cells) == expected);
}

static bool visit_reserved_memory(const void *dtb, int node, uint32_t address_cells,
                                  uint32_t size_cells, fdt_memory_visitor reserve, void *context)
{
    if (!node_enabled(dtb, node)) {
        return true;
    }
    int ranges_length;
    fdt_getprop(dtb, node, "ranges", &ranges_length);
    bool compatible = (ranges_length == 0 || ranges_length == -FDT_ERR_NOTFOUND) &&
                      reserved_cells_match(dtb, node, "#address-cells", address_cells) &&
                      reserved_cells_match(dtb, node, "#size-cells", size_cells);
    uint64_t total = 0;
    int child;
    fdt_for_each_subnode(child, dtb, node) {
        if (node_enabled(dtb, child) &&
            (!compatible || !visit_ranges(dtb, child, address_cells, size_cells, reserve, context, &total))) {
            return false;
        }
    }
    return child == -FDT_ERR_NOTFOUND;
}

bool fdt_scan_memory(const void *dtb, fdt_memory_visitor visit_ram,
                     fdt_memory_visitor reserve, void *context, uint64_t *total_size)
{
    /* Version 17 added the structure block size used to check the block layout. */
    if (dtb == NULL || fdt_check_header(dtb) != 0 || fdt_version(dtb) < 17) {
        return false;
    }
    uint32_t blob_size = fdt_totalsize(dtb);
    uint32_t structure_offset = fdt_off_dt_struct(dtb);
    uint32_t strings_offset = fdt_off_dt_strings(dtb);
    if (structure_offset > strings_offset || fdt_size_dt_struct(dtb) > strings_offset - structure_offset ||
        fdt_check_full(dtb, blob_size) != 0 ||
        !reserve((uintptr_t)dtb, blob_size, context) || !visit_reservation_map(dtb, reserve, context)) {
        return false;
    }

    uint32_t address_cells = root_cells(dtb, "#address-cells", 2);
    uint32_t size_cells = root_cells(dtb, "#size-cells", 1);
    uint64_t total = 0;
    int node;
    fdt_for_each_subnode(node, dtb, 0) {
        int length;
        const char *name = fdt_get_name(dtb, node, &length);
        /* fdt_get_name 返回的长度不含末尾的 '\0'，string_is 比较时需要计入它。 */
        if (string_is(name, length + 1, "reserved-memory")) {
            /* 遍历 /reserved-memory 下已启用的子节点，将 reg 指定的静态保留区交给 reserve。 */
            if (!visit_reserved_memory(dtb, node, address_cells, size_cells, reserve, context)) {
                return false;
            }
        } else {
            /*
             * 其余节点中只处理已启用且 device_type 为 "memory" 的节点。
             * 将其 reg 中的各段 RAM 交给 visit_ram，并累加到 total，此时尚未扣除保留区。
             */
            const char *type = fdt_getprop(dtb, node, "device_type", &length);
            if (string_is(type, length, "memory") && node_enabled(dtb, node) &&
                !visit_ranges(dtb, node, address_cells, size_cells, visit_ram, context, &total)) {
                return false;
            }
        }
    }
    if (node != -FDT_ERR_NOTFOUND || total == 0) {
        return false;
    }
    *total_size = total;
    return true;
}
