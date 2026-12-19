/* Run with tests/fdt.sh. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <libfdt.h>
#include "../src/arch/riscv/fdt.h"

static _Alignas(8) unsigned char dtb[65536];

static void test_mmio(const char *expected)
{
    struct fdt_info info;
    bool ok = fdt_parse(dtb, &info);
    if (strcmp(expected, "invalid") == 0) {
        assert(!ok);
        return;
    }
    assert(ok);
    const struct memory_map *windows = &info.virtio_mmio;
    if (strcmp(expected, "empty") == 0) {
        assert(windows->count == 0);
    } else if (strcmp(expected, "full") == 0) {
        assert(windows->count == MAX_MEMORY_RANGES);
    } else {
        assert(strcmp(expected, "mixed") == 0);
        assert(windows->count == 3);
        assert(memory_map_overlaps(windows, (struct memory_range){0x800, 0x1001}));
        assert(!memory_map_overlaps(windows, (struct memory_range){0x3000, 0x4000}));
        assert(windows->ranges[0].start == 0x100000001 && windows->ranges[0].end == 0x100000101);
        assert(windows->ranges[1].start == 0x1000 && windows->ranges[1].end == 0x2000);
        assert(windows->ranges[2].start == 0x2000 && windows->ranges[2].end == 0x3000);
    }
}

int main(int argc, char **argv)
{
    size_t size = fread(dtb, 1, sizeof(dtb), stdin);
    assert(size > 0 && size == fdt_totalsize(dtb));
    if (argc == 2) {
        test_mmio(argv[1]);
        return 0;
    }
    struct fdt_info info;
    assert(!fdt_parse(NULL, &info));
    assert(!fdt_parse(dtb, NULL));
    assert(fdt_parse(dtb, &info));
    assert(info.virtio_mmio.count == 0);
    assert(info.ram.count == 2);
    assert(info.ram.ranges[0].start == 0x100000000);
    assert(info.ram.ranges[0].end == 0x100008000);
    assert(info.ram.ranges[1].start == 0x2000 && info.ram.ranges[1].end == 0x4000);
    assert(info.reserved.count == 3);
    assert(info.reserved.ranges[0].start == (uintptr_t)dtb);
    assert(info.reserved.ranges[0].end == (uintptr_t)dtb + size);
    assert(info.reserved.ranges[1].start == 0x2000 && info.reserved.ranges[1].end == 0x2100);
    assert(info.reserved.ranges[2].start == 0x3000 && info.reserved.ranges[2].end == 0x4000);

    int node = fdt_path_offset(dtb, "/memory@100000000");
    int length;
    fdt32_t *reg = fdt_getprop_w(dtb, node, "reg", &length);
    assert(reg && length == 6 * sizeof(*reg));
    reg[0] = reg[1] = cpu_to_fdt32(UINT32_MAX);
    assert(!fdt_parse(dtb, &info));
    reg[0] = cpu_to_fdt32(1);
    reg[1] = cpu_to_fdt32(0);

    fdt32_t *cells = fdt_getprop_w(dtb, 0, "#address-cells", &length);
    assert(cells && length == sizeof(*cells));
    *cells = cpu_to_fdt32(3);
    assert(!fdt_parse(dtb, &info));
    *cells = cpu_to_fdt32(2);
    assert(fdt_parse(dtb, &info));

    /* 破坏保留表结束标记，不能越过结构块边界寻找下一个标记。 */
    dtb[fdt_off_mem_rsvmap(dtb) + sizeof(struct fdt_reserve_entry)] = 1;
    assert(!fdt_parse(dtb, &info));
    return 0;
}
