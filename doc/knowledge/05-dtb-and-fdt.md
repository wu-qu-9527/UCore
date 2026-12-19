# DTB 与 FDT

设备树用节点和属性描述硬件。内核可以从中读取 RAM 的范围、设备寄存器地址和中断编号。在 UCore 的启动路径上，QEMU `virt` 生成设备树，OpenSBI 通过 `a1` 把它在内存中的地址传给内核。 [QEMU `virt` 设备树说明](https://www.qemu.org/docs/master/system/riscv/virt.html#hardware-configuration-information) · [UCore 启动汇编](../../src/arch/riscv/boot.S)

## DTS、FDT 和 DTB

| 名称 | 含义 |
| --- | --- |
| **DTS**（Devicetree Source） | 人可以阅读和编辑的文本，用花括号表示节点和属性。 |
| **FDT**（Flattened Devicetree） | 把树压平成一段连续字节的二进制格式，用标记和偏移表示节点和属性。 |
| **DTB**（Devicetree Blob） | 按 FDT 格式编码好的那份二进制数据，可以保存成 `.dtb` 文件，也可以直接放在内存里。 |

可以把 FDT 理解为**格式**，DTB 理解为**按这个格式编码的设备树**。源码里的 `fdt_parse()` 收到的就是一个指向内存中 DTB 的指针。 [DTB 格式规范](https://devicetree-specification.readthedocs.io/en/stable/flattened-format.html) · [UCore 的 FDT 解析代码](../../src/arch/riscv/fdt.c)

## 二进制结构

从 `a1` 指向的地址开始，DTB 依次包含以下四部分。头部记录的偏移量都以 DTB 起始地址为基准，单位为字节。头部字段、保留表条目、结构标记和 `reg` 中的整数都采用大端序。[FDT 格式定义](../../third_party/libfdt/fdt.h)

| 部分 | 内容 |
| --- | --- |
| 头部 | 魔数 `0xd00dfeed`、总长度、版本号和各块的偏移量等。 |
| 内存保留块 | 每个条目由一个 64 位物理地址和一个 64 位长度组成，以 `(0, 0)` 结束。 |
| 结构块 | `FDT_BEGIN_NODE` 后跟节点名，`FDT_END_NODE` 结束当前节点。两者可以嵌套，`FDT_END` 标记整棵树结束。 |
| 字符串块 | 集中存放以空字符结尾的属性名，供不同节点复用。 |

例如，结构块中的一条属性记录由 `FDT_PROP`、值的字节数 `len`、名称偏移 `nameoff` 和属性值组成。解析器从**字符串块起点**加上 `nameoff` 找到属性名（如 `reg`），再从**结构块**读取对应的 `len` 字节。属性值的含义由属性名和所在节点决定。

## UCore 怎样用它读取 RAM

启动时，[`fdt_parse()`](../../src/arch/riscv/fdt.c) 借助内置的 [libfdt](../../third_party/libfdt/README.md) 校验一次 DTB，把 RAM、保留区和 VirtIO MMIO 窗口写入同一个 [`struct fdt_info`](../../src/arch/riscv/fdt.h)。启动栈只有 4 KiB，`kernel_main()` 将这个结构体放在静态存储区。内部的 `parse_memory()` 先填充 RAM 和保留区两张表。

1. **校验格式。** 检查头部、数据块边界和树的完整性。UCore 要求 FDT 版本至少为 17，根节点的地址和长度各占 1 或 2 个 32 位单元（cell）。
2. **记录保留区。** 将 DTB 自身和内存保留块中的区间写入 `reserved`，避免后续分配物理页时覆盖这些数据。
3. **读取 RAM。** 遍历根节点下已启用且 `device_type = "memory"` 的子节点。`parse_reg()` 按根节点指定的单元数拆分 `reg`，用 `read_cells()` 将大端单元组合成地址和长度，把每段 RAM 以 `[起始地址, 起始地址 + 长度)` 写入 `ram`。
4. **补充静态保留区。** 如果存在已启用的 `/reserved-memory`，再将其已启用子节点的 `reg` 区间写入 `reserved`。这些节点和内存保留块是两个独立的保留区来源。

两张表各能容纳 64 个非空区间。[`boot_memory_build()`](../../src/boot_memory.c) 合并 RAM 区间，扣除 OpenSBI、内核和 `reserved` 中的范围，再由 [`page_pool_init()`](../../src/page_pool.c) 选取最大的连续可用区间作为页池。若多个区间等长，优先选择起始地址最低的区间。其余区间暂不使用。

当前 QEMU 默认配置的设备树中，RAM 节点的一部分如下。

```dts
memory@80000000 {
    device_type = "memory";
    reg = <0x0 0x80000000 0x0 0x08000000>;
};
```

根节点的 `#address-cells` 和 `#size-cells` 都是 `2`，所以每组 `reg` 占 16 字节。前两个单元组成起始地址 `0x80000000`，后两个组成长度 `0x08000000`，即 **128 MiB**。写入 `ram` 的区间为 `[0x80000000, 0x88000000)`。`reg` 可以有多组地址和长度，内核逐段打印并汇总。 [内存节点规范](https://devicetree-specification.readthedocs.io/en/latest/chapter3-devicenodes.html#memory-node) · [启动内存解析与日志](../../src/boot_memory.c)

## 收集 VirtIO MMIO 窗口

[`fdt_parse()`](../../src/arch/riscv/fdt.c) 收集全部 RAM 后调用内部的 `parse_virtio_mmio()`。它在 `compatible` 字符串列表中精确匹配 `virtio,mmio`。禁用节点及禁用总线下的设备不参与收集。对于总线下的候选节点，当前实现要求每一级总线都有空的 `ranges` 属性，确保可以直接使用子总线地址。缺少该属性或需要地址转换时返回失败。

例如，本机 QEMU 的 `/soc` 声明地址和长度各占两个单元。其子节点的 `reg = <0 0x10008000 0 0x1000>` 对应物理区间 `[0x10008000, 0x10009000)`。即使相邻窗口首尾相接，也要保留各自的起址。解析器在追加窗口前检查它与已有窗口和全部 RAM 是否重叠。即使设备节点出现在 RAM 节点之前，也能发现冲突。

运行 [`./tests/storage.sh`](../../tests/storage.sh) 可以对照导出的 `virtio-mmio.txt` 和内核报告的窗口数量。空插槽也有设备树节点，实际设备类型需要映射后读取 `DeviceID` 才能确认。地址计算和访问过程见 [MMIO 与 VirtIO 设备寄存器](12-mmio-and-virtio.md)。

## 在本机查看

在 Linux 上从仓库根目录运行下面的命令。QEMU 会导出 DTB 并退出，`dtc` 将它转换成可读的 DTS，再筛出 RAM 节点。

```bash
. ./env.sh
./build.sh
qemu-system-riscv64 -machine 'virt,dumpdtb=build/virt.dtb' -bios "$UCORE_BIOS" -smp 1 -nographic -kernel build/kernel.elf
dtc -I dtb -O dts build/virt.dtb | grep -A 3 'memory@'
```

在 Windows 上从仓库根目录运行对应的 PowerShell 命令。

```powershell
. .\env.ps1
.\build.ps1
qemu-system-riscv64.exe -machine 'virt,dumpdtb=build/virt.dtb' -bios default -smp 1 -nographic -kernel .\build\kernel.elf
dtc.exe -I dtb -O dts .\build\virt.dtb | Select-String 'memory@' -Context 0,3
```
