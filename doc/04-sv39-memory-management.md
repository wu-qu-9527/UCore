# Sv39 内存管理

Sv39 是 RV64 的三级分页方案。内核把物理页分配给页表或程序，再通过页表指定**哪个虚拟页映射到哪个物理页**以及允许哪些访问。本文以 UCore 当前的启动地址为起点，说明如何读懂页表、手算一次地址转换，以及启用分页时如何验证第一条指令仍能执行。 [RISC-V Sv39 规范](https://docs.riscv.org/reference/isa/v20240411/_attachments/riscv-privileged.pdf#page=116)

## UCore 当前的内存布局

QEMU 按 ELF 的 `PT_LOAD` 把内核装入客户机物理内存。OpenSBI 以 S 模式跳到 `_start`，入口 `0x80200000` 处的 `satp` 为 `0`，对应 **Bare** 模式。此时地址直接用于物理访问，启动汇编用链接脚本定义的 `__stack_top` 设置栈指针。进入 C 后，UCore 先读设备树并安装 trap 入口，再建立内核恒等映射并启用 Sv39。 [ELF 加载过程](01-elf-format.md#elf-如何进入我们的内核) · [内核启动流程](../src/kernel.c) · [OpenSBI 的模式切换](https://github.com/riscv-software-src/opensbi/blob/v1.8.1/lib/sbi/sbi_hart.c#L3163)

把这三个地址分开看：ELF **文件偏移**指出字节存在哪里，**物理地址**指出 QEMU 把字节放到哪儿，启用分页后，CPU 用**虚拟地址**取指和读写，页表再把它翻译成目标物理地址。

## 虚拟地址（Virtual Address，VA）

启用 Sv39 后，S/U 模式的取指地址和读写指令算出的地址进入 MMU，作为虚拟地址。页表属于一个地址空间，所以相同的虚拟地址可以在不同地址空间中指向不同的物理页。

Sv39 的有效地址宽度为 39 位。RV64 寄存器里的高位 `63:39` 必须与位 `38` 一致，否则访问会触发页故障。低地址区是 `0x0000_0000_0000_0000` 到 `0x0000_003f_ffff_ffff`，高地址区是 `0xffff_ffc0_0000_0000` 到 `0xffff_ffff_ffff_ffff`。 [Sv39 地址格式](https://docs.riscv.org/reference/isa/v20240411/_attachments/riscv-privileged.pdf#page=117)

```text
 63                 39 38      30 29      21 20      12 11          0
+---------------------+----------+----------+----------+-------------+
| 位 38 的符号扩展     |  VPN[2]  |  VPN[1]  |  VPN[0]  |  页内偏移   |
+---------------------+----------+----------+----------+-------------+
```

`VPN` 是虚拟页号。拆成 `VPN[2]`、`VPN[1]`、`VPN[0]` 后，每个 9 位字段分别用来选中对应层级的一个页表项。查表从第 2 级根页表开始，依次向下，遇到叶子项就停止。低 12 位表示这次访问离 4 KiB 页起点的距离。 [Sv39 页表结构](https://docs.riscv.org/reference/isa/v20240411/_attachments/riscv-privileged.pdf#page=117)

## 物理地址（Physical Address，PA）

物理地址用于实际访问内存或设备。QEMU `virt` 的平台布局决定哪些物理地址对应 RAM，哪些地址对应内存映射设备。Sv39 的转换结果最多可编码 56 位物理地址，其中 `PPN` 是 44 位物理页号，低 12 位是页内偏移。 [Sv39 物理地址格式](https://docs.riscv.org/reference/isa/v20240411/_attachments/riscv-privileged.pdf#page=117)

| PA 位范围 | 字段 | 宽度 |
| --- | --- | --- |
| `55:30` | `PPN[2]` | 26 位 |
| `29:21` | `PPN[1]` | 9 位 |
| `20:12` | `PPN[0]` | 9 位 |
| `11:0` | 页内偏移 | 12 位 |

对于普通 4 KiB 页，MMU 取叶子项中的 `PPN`，加上原虚拟地址的页内偏移。下文示例的物理地址 `0x8021_2123` 可以拆成物理页号 `0x80212` 和偏移 `0x123`。物理页起始地址是 `0x80212 << 12 = 0x8021_2000`。

## `satp` 如何指定根页表

| RV64 位范围 | 字段 | 含义 |
| --- | --- | --- |
| `63:60` | `MODE` | `0` 是 Bare，`8` 是 Sv39。 |
| `59:44` | `ASID` | 地址空间编号，用于区分不同地址空间的缓存转换。字段最多 16 位，硬件可能只实现其中一部分。 |
| `43:0` | `PPN` | 根页表的物理页号，等于根页表的物理地址右移 12 位。 |

根页表和下一级页表都按 4 KiB 对齐。硬件遍历使用页表的**物理地址**。内核若在启用分页后修改页表，则通过内核地址空间中的映射访问这些物理页。单 hart 的初始内核可以先使用 ASID `0`。 [RISC-V `satp` 规范](https://docs.riscv.org/reference/isa/v20240411/_attachments/riscv-privileged.pdf#page=107)

## 页表项（Page Table Entry，PTE）

PTE 是保存在页表内存中的 64 位记录。一个页表有 `512` 项，每项 `8` 字节，正好占用一个 4 KiB 物理页。给定本级页表物理基址和本级 `VPN` 索引，就能算出 PTE 自身存放的位置，即 `页表基址 + VPN 索引 × 8`。

| PTE 位 | 字段 | 用途 |
| --- | --- | --- |
| `0` | `V` | 有效位，`0` 表示本项无效。 |
| `1`、`2`、`3` | `R`、`W`、`X` | 读、写、执行权限。可写页同时需要 `R=1`。 |
| `4` | `U` | 用户页标记。U 模式访问要求 `U=1`。S 模式访问用户页数据受 `sstatus.SUM` 控制，S 模式取指要求 `U=0`。 |
| `5` | `G` | 全局映射标记，适用于各个 ASID 共有的映射。 |
| `6`、`7` | `A`、`D` | 访问位、脏位。分别记录访问和写入。 |
| `9:8` | `RSW` | 操作系统可用的位。 |
| `18:10` | `PPN[0]` | 页号的低 9 位，对应物理地址 `20:12`。 |
| `27:19` | `PPN[1]` | 页号的中间 9 位，对应物理地址 `29:21`。 |
| `53:28` | `PPN[2]` | 页号的高 26 位，对应物理地址 `55:30`。 |
| `63:54` | 扩展或保留位 | 基础 Sv39 页表填零。启用相应扩展时按扩展定义编码。 |

- **非叶子项**使用 `V=1` 和 `R=W=X=0`，`PPN` 指向下一级页表。基础实现把这类项的 `U/A/D` 清零。
- **叶子项**使用 `V=1` 和有效的 `R/W/X` 组合，`PPN` 指向目标物理页。`W=1、R=0` 是无效组合。
- **大页**也是叶子项。第 0、1、2 级叶子项分别映射 4 KiB、2 MiB、1 GiB。大页的虚拟基址和物理基址都要求按映射大小对齐。

PTE 的三个 `PPN` 字段合起来指向一个物理页。转换 4 KiB 页时，三个字段都来自叶子项。转换 2 MiB 页时，结果地址的 `PPN[0]` 取自 `VPN[0]`。转换 1 GiB 页时，结果地址的 `PPN[1]` 和 `PPN[0]` 都取自对应的 `VPN` 字段。 [RISC-V 页表遍历算法](https://docs.riscv.org/reference/isa/v20240411/_attachments/riscv-privileged.pdf#page=115)

处理 `A/D` 时要考虑平台约定。支持并采用 `Svade` 的配置会在访问 `A=0` 的页或写入 `D=0` 的页时触发页故障，采用硬件更新的配置则可由硬件置位。初始内核静态映射若无需跟踪访问情况，可以把叶子项的 `A` 置 `1`，并把可写页的 `D` 置 `1`。 [PTE 权限与 A/D 位](https://docs.riscv.org/reference/isa/v20240411/_attachments/riscv-privileged.pdf#page=112) · [Sv39 大页与 PTE 格式](https://docs.riscv.org/reference/isa/v20240411/_attachments/riscv-privileged.pdf#page=118)

## 手算一次地址转换

假设示例页表要把虚拟地址 `0x0000_0000_4040_3123` 映射到物理地址 `0x0000_0000_8021_2123`。将虚拟地址按位拆开，得到 `VPN[2]=1`、`VPN[1]=2`、`VPN[0]=3`，页内偏移为 `0x123`。假设根页表位于物理地址 `0x8040_0000`，ASID 为 `0`，则 `satp` 的编码是 `0x8000_0000_0008_0400`。

| 层级 | 当前页表物理基址 | 索引与 PTE 物理地址 | PTE 值与含义 |
| --- | --- | --- | --- |
| 第 2 级 | `0x8040_0000` | `1`，`0x8040_0008` | `0x2010_0401`，指向 `0x8040_1000` |
| 第 1 级 | `0x8040_1000` | `2`，`0x8040_1010` | `0x2010_0801`，指向 `0x8040_2000` |
| 第 0 级 | `0x8040_2000` | `3`，`0x8040_2018` | `0x2008_4843`，只读叶子页 `0x8021_2000`，设置了 `V/R/A` |

叶子 PTE 存放在物理地址 `0x8040_2018`，读出的值是 `0x2008_4843`。取出值的 `53:10` 位得到 `PPN = 0x80212`，低 10 位 `0x43` 表明此项设置了 `V/R/A`。最后把 `PPN` 左移 12 位，再加上虚拟地址里的偏移 `0x123`，得到实际访问的物理地址 `0x8021_2123`。

## 从 Bare 切换到 Sv39

1. **分配物理页。** 从平台报告的可用 RAM 范围选取 4 KiB 对齐的页，避开固件保留区、内核镜像和启动时仍在使用的数据。分配页表页后先清零，使空表项的 `V=0`。
2. **搭建内核的首次映射。** 先映射启用分页后的下一条指令、当前栈、将要访问的内核数据和 trap 入口，并安装一个在切换期间能报告页故障的 `stvec` 入口。当前 UCore 的链接地址和加载地址相同，所以用 4 KiB 恒等映射，令这些页的 `VA = PA`。代码和只读数据所在段设为 `R+X`，可写数据、页表和栈所在段设为 `R+W`。若要给 `.rodata` 单独赋予 `R` 权限，需先在链接布局中把它与代码分到不同页。 [UCore 页表实现](../src/arch/riscv/sv39.c)
3. **装入根页表并同步。** 用根页表的物理页号构造 `satp`。单 hart 的初次切换可用下面的保守顺序，用 `sfence.vma` 排序页表写入和硬件查表，并清除旧转换。 [RISC-V `SFENCE.VMA` 规范](https://docs.riscv.org/reference/isa/v20240411/_attachments/riscv-privileged.pdf#page=108)

   ```asm
   sfence.vma x0, x0
   csrw satp, a0        # a0 持有 MODE=Sv39、ASID 和根页表 PPN
   sfence.vma x0, x0
   ```

4. **验证映射。** UCore 的用户代码和常量位于独立的 `R+X+U` 页面，用户栈位于独立的 `R+W+U` 页面。内核和用户程序共用启动时建立的根页表，通过 `U` 位限制用户程序能访问的页面。冒烟测试会确认两个 App 交替输出 10 轮 `A`、`B`，随后内核正常关机。 [UCore 用户页映射](../src/arch/riscv/sv39.c)

更新映射后，`sfence.vma` 用于排序页表写入与后续硬件查表，并使匹配的旧转换失效。`sfence.vma x0, x0` 针对当前 hart 的所有虚拟地址和 ASID，也涵盖全局映射。多 hart 共享页表时，还需要让使用该映射的其他 hart 完成同步。 [RISC-V 地址转换缓存同步](https://docs.riscv.org/reference/isa/v20240411/_attachments/riscv-privileged.pdf#page=108)

## 页故障怎么查

对委托给 S 模式的页故障，先读 `scause` 的原因编号。`12` 是取指页故障，`13` 是读页故障，`15` 是写入或原子操作页故障。`sepc` 指向引发故障的指令，`stval` 在提供地址时记录出错的虚拟地址。 [UCore 的 Trap 寄存器笔记](03-riscv-interrupt-registers.md)

1. 检查地址高位是否正确符号扩展，并按 `VPN[2] → VPN[1] → VPN[0]` 查看每级 PTE。
2. 检查叶子项的 `R/W/X/U`、大页对齐和 `A/D`，确认访问类型与权限匹配。
3. 核对 `satp` 指向的根物理页，以及修改页表后的 `sfence.vma`。如果修好了可重试的页故障，保留 `sepc`，让 `sret` 回到原指令。

## 从当前 UCore 验证启动地址

以下命令从仓库根目录运行。`readelf` 查看内核加载地址和启动栈符号，QEMU 跟踪查看内核启动期间的 `satp`。

```bash
. ./env.sh
./build.sh
riscv64-unknown-elf-readelf -lW build/kernel.elf
riscv64-unknown-elf-readelf -sW build/kernel.elf | grep -E '[[:space:]](_start|__stack_top)$'
./run.sh -d cpu -dfilter '0x80200000+0x10000' -D build/sv39-boot.log
awk '/^[[:space:]]*satp[[:space:]]/ && !seen[$0]++' build/sv39-boot.log
```

在 Windows 上使用以下 PowerShell 命令。

```powershell
. .\env.ps1
.\build.ps1
riscv64-unknown-elf-readelf.exe -lW .\build\kernel.elf
riscv64-unknown-elf-readelf.exe -sW .\build\kernel.elf | Select-String '\b(_start|__stack_top)\s*$'
qemu-system-riscv64.exe -machine virt -bios default -smp 1 -nographic -kernel .\build\kernel.elf -d cpu -dfilter '0x80200000+0x10000' -D .\build\sv39-boot.log
Select-String -LiteralPath .\build\sv39-boot.log -Pattern '^\s*satp\s' | Select-Object -ExpandProperty Line -Unique
```

跟踪先显示 `satp = 0x0`，随后出现最高十六进制位为 `8` 的值。此值应与串口的 `Sv39 enabled satp=...` 一致。将其中的 `PPN` 左移 12 位，应得到 `Sv39 initialized root=...` 打印的根页表物理地址。随后的三条定时器日志用于确认分页启用后仍能处理中断。
