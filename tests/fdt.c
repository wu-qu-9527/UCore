/* Run with tests/fdt.sh. */
#include <assert.h>
#include <stdio.h>
#include <libfdt.h>
#include "../src/arch/riscv/fdt.h"

static _Alignas(8) unsigned char dtb[8192];

int main(void)
{
    size_t size = fread(dtb, 1, sizeof(dtb), stdin);
    assert(size > 0 && size == fdt_totalsize(dtb));
    struct fdt_memory memory;
    assert(fdt_parse_memory(dtb, &memory));
    assert(memory.ram.count == 2);
    assert(memory.ram.ranges[0].start == 0x100000000);
    assert(memory.ram.ranges[0].end == 0x100008000);
    assert(memory.ram.ranges[1].start == 0x2000 && memory.ram.ranges[1].end == 0x4000);
    assert(memory.reserved.count == 3);
    assert(memory.reserved.ranges[0].start == (uintptr_t)dtb);
    assert(memory.reserved.ranges[0].end == (uintptr_t)dtb + size);
    assert(memory.reserved.ranges[1].start == 0x2000 && memory.reserved.ranges[1].end == 0x2100);
    assert(memory.reserved.ranges[2].start == 0x3000 && memory.reserved.ranges[2].end == 0x4000);

    int node = fdt_path_offset(dtb, "/memory@100000000");
    int length;
    fdt32_t *reg = fdt_getprop_w(dtb, node, "reg", &length);
    assert(reg && length == 6 * sizeof(*reg));
    reg[0] = reg[1] = cpu_to_fdt32(UINT32_MAX);
    assert(!fdt_parse_memory(dtb, &memory));
    reg[0] = cpu_to_fdt32(1);
    reg[1] = cpu_to_fdt32(0);

    fdt32_t *cells = fdt_getprop_w(dtb, 0, "#address-cells", &length);
    assert(cells && length == sizeof(*cells));
    *cells = cpu_to_fdt32(3);
    assert(!fdt_parse_memory(dtb, &memory));
    *cells = cpu_to_fdt32(2);
    assert(fdt_parse_memory(dtb, &memory));

    /* 破坏保留表结束标记，不能越过结构块边界寻找下一个标记。 */
    dtb[fdt_off_mem_rsvmap(dtb) + sizeof(struct fdt_reserve_entry)] = 1;
    assert(!fdt_parse_memory(dtb, &memory));
    return 0;
}
