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

static bool valid_dtb(const void *dtb)
{
    if (dtb == NULL || fdt_check_header(dtb) != 0 || fdt_version(dtb) < 17) {
        return false;
    }
    uint32_t structure = fdt_off_dt_struct(dtb);
    uint32_t strings = fdt_off_dt_strings(dtb);
    return structure <= strings && fdt_size_dt_struct(dtb) <= strings - structure &&
           fdt_check_full(dtb, fdt_totalsize(dtb)) == 0;
}

static bool parse_memory(const void *dtb, struct fdt_info *info)
{
    uint32_t address_cells = cell_count(dtb, 0, "#address-cells", 2);
    uint32_t size_cells = cell_count(dtb, 0, "#size-cells", 1);
    if (address_cells < 1 || address_cells > 2 || size_cells < 1 || size_cells > 2) {
        return false;
    }

    info->ram.count = 0;
    info->reserved.count = 0;
    if (!append_range(&info->reserved, (uintptr_t)dtb, fdt_totalsize(dtb)) ||
        !parse_reservations(dtb, &info->reserved)) {
        return false;
    }

    int node;
    fdt_for_each_subnode(node, dtb, 0) {
        int length;
        const char *type = fdt_getprop(dtb, node, "device_type", &length);
        if (length == sizeof("memory") && memcmp(type, "memory", sizeof("memory")) == 0 &&
            node_enabled(dtb, node) && !parse_reg(dtb, node, address_cells, size_cells, &info->ram)) {
            return false;
        }
    }
    if (node != -FDT_ERR_NOTFOUND || info->ram.count == 0) {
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
            !parse_reg(dtb, node, address_cells, size_cells, &info->reserved)) {
            return false;
        }
    }
    return node == -FDT_ERR_NOTFOUND;
}

static bool parse_mmio_window(const void *dtb, int node, struct fdt_info *info)
{
    /* reg 的单元数由直接父节点决定。根节点下的设备直接使用物理地址。 */
    int parent = fdt_parent_offset(dtb, node);
    if (parent < 0) {
        return false;
    }
    bool direct = true;
    for (int bus = parent; bus != 0; bus = fdt_parent_offset(dtb, bus)) {
        if (bus < 0) {
            return false;
        }
        if (!node_enabled(dtb, bus)) {
            return true;
        }
        /* 空 ranges 表示恒等映射。缺失或非空时不能直接把总线地址当物理地址。 */
        int length;
        fdt_getprop(dtb, bus, "ranges", &length);
        if (length != 0) {
            direct = false;
        }
    }
    uint32_t address_cells = cell_count(dtb, parent, "#address-cells", 2);
    uint32_t size_cells = cell_count(dtb, parent, "#size-cells", 1);
    if (!direct || address_cells < 1 || address_cells > 2 || size_cells < 1 || size_cells > 2) {
        return false;
    }

    /* 每个传输节点只描述一个寄存器窗口。相邻窗口不能合并。 */
    int length;
    const fdt32_t *reg = fdt_getprop(dtb, node, "reg", &length);
    if (reg == NULL || length != (int)((address_cells + size_cells) * sizeof(*reg))) {
        return false;
    }
    uint64_t base = read_cells(reg, address_cells);
    uint64_t size = read_cells(reg + address_cells, size_cells);
    if (size == 0 || size > UINT64_MAX - base) {
        return false;
    }
    struct memory_range window = {base, base + size};
    if (memory_map_overlaps(&info->virtio_mmio, window) || memory_map_overlaps(&info->ram, window)) {
        return false;
    }
    return append_range(&info->virtio_mmio, base, size);
}

static bool parse_virtio_mmio(const void *dtb, struct fdt_info *info)
{
    info->virtio_mmio.count = 0;
    int node = 0;
    while ((node = fdt_next_node(dtb, node, NULL)) >= 0) {
        if (!node_enabled(dtb, node)) {
            continue;
        }
        int match = fdt_stringlist_search(dtb, node, "compatible", "virtio,mmio");
        if (match == -FDT_ERR_NOTFOUND) {
            continue;
        }
        if (match < 0 || !parse_mmio_window(dtb, node, info)) {
            return false;
        }
    }
    return node == -FDT_ERR_NOTFOUND;
}

bool fdt_parse(const void *dtb, struct fdt_info *info)
{
    /* 完整性只检查一次。先收集全部 RAM，再逐个核对设备窗口。 */
    return info != NULL && valid_dtb(dtb) &&
           parse_memory(dtb, info) && parse_virtio_mmio(dtb, info);
}
