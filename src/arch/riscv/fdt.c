#include "fdt.h"
#include "../../memory.h"

#include <libfdt.h>

static bool node_enabled(const void *dtb, int node)
{
    int length;
    const char *status = fdt_getprop(dtb, node, "status", &length);
    return length == -FDT_ERR_NOTFOUND ||
           (length == 5 && memcmp(status, "okay", 5) == 0) ||
           (length == 3 && memcmp(status, "ok", 3) == 0);
}

/* 缺失时使用默认值，格式错误则返回不支持的单元数 0。 */
static uint32_t cell_count(const void *dtb, int node, const char *name, uint32_t fallback)
{
    int length;
    const fdt32_t *value = fdt_getprop(dtb, node, name, &length);
    if (length == -FDT_ERR_NOTFOUND) {
        return fallback;
    }
    return length == sizeof(*value) ? fdt32_ld(value) : 0;
}

static bool append_range(struct memory_map *map, uint64_t base, uint64_t size)
{
    if (size == 0) {
        return true;
    }
    if (size > UINT64_MAX - base || map->count == MAX_MEMORY_RANGES) {
        return false;
    }
    map->ranges[map->count++] = (struct memory_range){base, base + size};
    return true;
}

static uint64_t read_cells(const fdt32_t *cells, uint32_t count)
{
    uint64_t high = fdt32_ld(cells);
    return count == 1 ? high : (high << 32) | fdt32_ld(cells + 1);
}

static bool parse_reg(const void *dtb, int node, uint32_t address_cells, uint32_t size_cells,
                      struct memory_map *map)
{
    int length;
    const fdt32_t *reg = fdt_getprop(dtb, node, "reg", &length);
    uint32_t stride = address_cells + size_cells;
    if (reg == NULL || length == 0 || length % (stride * sizeof(*reg)) != 0) {
        return false;
    }

    const fdt32_t *end = reg + length / sizeof(*reg);
    for (; reg < end; reg += stride) {
        uint64_t base = read_cells(reg, address_cells);
        uint64_t size = read_cells(reg + address_cells, size_cells);
        if (!append_range(map, base, size)) {
            return false;
        }
    }
    return true;
}

static bool parse_reservations(const void *dtb, struct memory_map *reserved)
{
    /* 保留表必须在结构块之前以 (0, 0) 结束。 */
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
        if (!append_range(reserved, base, size)) {
            return false;
        }
    }
    return false;
}

bool fdt_parse_memory(const void *dtb, struct fdt_memory *memory)
{
    if (dtb == NULL || fdt_check_header(dtb) != 0 || fdt_version(dtb) < 17) {
        return false;
    }
    uint32_t structure = fdt_off_dt_struct(dtb);
    uint32_t strings = fdt_off_dt_strings(dtb);
    if (structure > strings || fdt_size_dt_struct(dtb) > strings - structure ||
        fdt_check_full(dtb, fdt_totalsize(dtb)) != 0) {
        return false;
    }

    uint32_t address_cells = cell_count(dtb, 0, "#address-cells", 2);
    uint32_t size_cells = cell_count(dtb, 0, "#size-cells", 1);
    if (address_cells < 1 || address_cells > 2 || size_cells < 1 || size_cells > 2) {
        return false;
    }

    memory->ram.count = 0;
    memory->reserved.count = 0;
    if (!append_range(&memory->reserved, (uintptr_t)dtb, fdt_totalsize(dtb)) ||
        !parse_reservations(dtb, &memory->reserved)) {
        return false;
    }

    int node;
    fdt_for_each_subnode(node, dtb, 0) {
        int length;
        const char *type = fdt_getprop(dtb, node, "device_type", &length);
        if (length == sizeof("memory") && memcmp(type, "memory", sizeof("memory")) == 0 &&
            node_enabled(dtb, node) && !parse_reg(dtb, node, address_cells, size_cells, &memory->ram)) {
            return false;
        }
    }
    if (node != -FDT_ERR_NOTFOUND || memory->ram.count == 0) {
        return false;
    }

    int reserved = fdt_path_offset(dtb, "/reserved-memory");
    if (reserved < 0) {
        return reserved == -FDT_ERR_NOTFOUND;
    }
    if (!node_enabled(dtb, reserved)) {
        return true;
    }
    /* 只支持与根节点采用相同地址格式、无需地址转换的静态保留区。 */
    int length;
    fdt_getprop(dtb, reserved, "ranges", &length);
    if ((length != 0 && length != -FDT_ERR_NOTFOUND) ||
        cell_count(dtb, reserved, "#address-cells", address_cells) != address_cells ||
        cell_count(dtb, reserved, "#size-cells", size_cells) != size_cells) {
        return false;
    }
    fdt_for_each_subnode(node, dtb, reserved) {
        if (node_enabled(dtb, node) &&
            !parse_reg(dtb, node, address_cells, size_cells, &memory->reserved)) {
            return false;
        }
    }
    return node == -FDT_ERR_NOTFOUND;
}
