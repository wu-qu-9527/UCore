# DTB 与 FDT

设备树用节点和属性描述硬件。内核可以从中读取 RAM 的范围、设备寄存器地址和中断编号。在 UCore 的启动路径上，QEMU `virt` 生成设备树，OpenSBI 通过 `a1` 把它在内存中的地址传给内核。 [QEMU `virt` 设备树说明](https://www.qemu.org/docs/master/system/riscv/virt.html#hardware-configuration-information) · [UCore 启动汇编](../src/arch/riscv/boot.S)

## DTS、FDT 和 DTB

| 名称 | 含义 |
| --- | --- |
| **DTS**（Devicetree Source） | 人可以阅读和编辑的文本，用花括号表示节点和属性。 |
| **FDT**（Flattened Devicetree） | 把树压平成一段连续字节的二进制格式，用标记和偏移表示节点和属性。 |
| **DTB**（Devicetree Blob） | 按 FDT 格式编码好的那份二进制数据，可以保存成 `.dtb` 文件，也可以直接放在内存里。 |

可以把 FDT 理解为**格式**，DTB 理解为**按这个格式编码的设备树**。源码里的 `fdt_scan_memory()` 收到的就是一个指向内存中 DTB 的指针。 [DTB 格式规范](https://devicetree-specification.readthedocs.io/en/stable/flattened-format.html) · [UCore 的 FDT 解析代码](../src/arch/riscv/fdt.c)

## 二进制结构

DTB 的头部包含魔数 `0xd00dfeed`、总长度和各数据块的偏移。后面的**内存保留块**列出保留范围，**结构块**按顺序存放节点、属性和值，**字符串块**集中保存属性名。头部字段、结构标记和 `reg` 的 32 位单元都按大端序编码。 [DTB 头部与数据块](https://devicetree-specification.readthedocs.io/en/stable/flattened-format.html#header)

## UCore 怎样用它读取 RAM

启动时，`fdt_scan_memory()` 用内置的 `libfdt` 校验 DTB、通过独立的回调报告 RAM 和保留区。保留区包括 DTB 本身、内存保留表中的区间和 `/reserved-memory` 下由 `reg` 指定的静态区间。当前内核只打印并汇总 RAM，忽略保留区回调。 [libfdt 来源](../third_party/libfdt/README.md)

当前 QEMU 默认配置的设备树中，RAM 节点的一部分如下。

```dts
memory@80000000 {
    device_type = "memory";
    reg = <0x0 0x80000000 0x0 0x08000000>;
};
```

根节点的 `#address-cells` 和 `#size-cells` 都是 `2`，所以 `reg` 中前两个 32 位单元组成起始地址，后两个组成长度。UCore 由此读出 RAM 从 `0x80000000` 开始，大小为 `0x08000000`，即 **128 MiB**。`reg` 可以有多组地址和长度，内核逐段打印并汇总。 [内存节点规范](https://devicetree-specification.readthedocs.io/en/latest/chapter3-devicenodes.html#memory-node) · [内核启动日志实现](../src/kernel.c)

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
