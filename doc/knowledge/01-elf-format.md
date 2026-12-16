# ELF 格式解析

ELF（Executable and Linkable Format）用来存放目标文件、可执行文件和共享库。我们编译出的 `build/kernel.elf` 是一个 **64 位、小端序、RISC-V 可执行文件**。从它可以读出内核入口、要复制到内存的文件字节，以及需要预留并清零的内存范围。 [ELF 文件头规范](https://gabi.xinuos.com/elf/02-eheader.html)

## 在本机查看内核 ELF

在 Linux 上从仓库根目录执行下面的命令。示例数值取自一次内核构建。改动字符串、编译选项或工具链后，尺寸和文件偏移可能随之变化。

```bash
. ./env.sh
./build.sh
riscv64-unknown-elf-readelf -h  build/kernel.elf
riscv64-unknown-elf-readelf -lW build/kernel.elf
riscv64-unknown-elf-readelf -SW build/kernel.elf
riscv64-unknown-elf-readelf -sW build/kernel.elf
```

在 Windows 上从仓库根目录运行对应的 PowerShell 命令。

```powershell
. .\env.ps1
.\build.ps1
riscv64-unknown-elf-readelf.exe -h  .\build\kernel.elf
riscv64-unknown-elf-readelf.exe -lW .\build\kernel.elf
riscv64-unknown-elf-readelf.exe -SW .\build\kernel.elf
riscv64-unknown-elf-readelf.exe -sW .\build\kernel.elf
```

| 结构 | 工具选项 | 从中读取的信息 |
| --- | --- | --- |
| ELF header（文件头） | `-h` | 文件类型、架构、入口地址、两张表的位置和项数 |
| Program header table（程序头表） | `-lW` | 段（segment）的文件范围、内存范围和权限 |
| Section header table（节头表） | `-SW` | 节（section）的名字、类型、地址和大小 |
| Symbol table（符号表） | `-sW` | `_start`、`kernel_main`、`__stack_top` 等符号的值 |

链接器按节组织代码和数据，加载器按 `PT_LOAD` 段建立运行时的内存布局。一个段可以包含多个节。本项目的第一个加载段同时包含 `.text` 和 `.rodata`。 [程序头与段](https://gabi.xinuos.com/elf/07-pheader.html) · [节头与节](https://gabi.xinuos.com/elf/03-sheader.html)

## 从字节读出 ELF 文件头

在 Linux 上用 `od -Ax -tx1 -N 64 build/kernel.elf` 查看开头 64 字节。在 Windows 上用 `Format-Hex -LiteralPath .\build\kernel.elf` 查看文件。开头 64 字节如下，左列是从文件起始位置算起的十六进制偏移。

```text
0000  7F 45 4C 46 02 01 01 00 00 00 00 00 00 00 00 00
0010  02 00 F3 00 01 00 00 00 00 00 20 80 00 00 00 00
0020  40 00 00 00 00 00 00 00 E0 1B 00 00 00 00 00 00
0030  01 00 00 00 40 00 38 00 03 00 40 00 11 00 10 00
```

前 16 字节称为 `e_ident`。`7F 45 4C 46` 是 ELF 魔数，紧随其后的 `02` 表示 ELF64，`01` 表示小端序。小端序把整数的低位字节放在较小的文件偏移处。例如，偏移 `0x18` 的 `00 00 20 80 00 00 00 00` 解码后是 `0x80200000`。 [ELF 文件标识与字节序](https://gabi.xinuos.com/elf/02-eheader.html)

| 文件偏移 | 字段 | 字节数 | 本次构建的值和含义 |
| --- | --- | ---: | --- |
| `0x10` | `e_type` | 2 | `2`，`ET_EXEC` 可执行文件 |
| `0x12` | `e_machine` | 2 | `0xF3`，RISC-V |
| `0x14` | `e_version` | 4 | `1`，当前 ELF 格式版本 |
| `0x18` | `e_entry` | 8 | `0x80200000`，ELF 记录的入口地址 |
| `0x20` | `e_phoff` | 8 | `0x40`，程序头表的文件偏移 |
| `0x28` | `e_shoff` | 8 | `0x1BE0`，节头表的文件偏移 |
| `0x30` | `e_flags` | 4 | `0x1`，RVC 标志和软浮点 ABI |
| `0x34` | `e_ehsize` | 2 | `0x40`，ELF 文件头大小为 64 字节 |
| `0x36` | `e_phentsize` | 2 | `0x38`，每个程序头占 56 字节 |
| `0x38` | `e_phnum` | 2 | `3` 个程序头 |
| `0x3A` | `e_shentsize` | 2 | `0x40`，每个节头占 64 字节 |
| `0x3C` | `e_shnum` | 2 | `17` 个节头 |
| `0x3E` | `e_shstrndx` | 2 | `16`，节名字符串表的节头索引 |

这些偏移按 ELF64 文件头布局计算。RISC-V 的机器编号和 `e_flags` 由处理器 ABI 定义。 [ELF 文件头字段](https://gabi.xinuos.com/elf/02-eheader.html) · [RISC-V ELF ABI](https://riscv-non-isa.github.io/riscv-elf-psabi-doc/#elf-object-files)

## 从程序头还原内存布局

程序头表的第 `i` 项位于 `e_phoff + i × e_phentsize`，从 `i = 0` 开始。本文件三项的偏移是 `0x40`、`0x78` 和 `0xB0`。第一项是 RISC-V 属性信息，后两项是 `PT_LOAD` 加载段。 [程序头格式](https://gabi.xinuos.com/elf/07-pheader.html)

| 程序头内偏移 | ELF64 字段 | 作用 |
| --- | --- | --- |
| `+0x00` | `p_type` | 段类型，`1` 表示 `PT_LOAD` |
| `+0x04` | `p_flags` | 段权限，`R=4`、`W=2`、`X=1` |
| `+0x08` | `p_offset` | 段内容的文件起始偏移 |
| `+0x10` | `p_vaddr` | 段的运行时虚拟地址 |
| `+0x18` | `p_paddr` | 物理地址字段，本实验的两个加载段都与 `p_vaddr` 相同 |
| `+0x20` | `p_filesz` | 段占用的文件字节数 |
| `+0x28` | `p_memsz` | 段占用的内存字节数 |
| `+0x30` | `p_align` | 段的对齐要求，本实验的加载段为 `0x1000` |

前两项字段各占 4 字节，其余各占 8 字节。以文件偏移 `0x78` 的程序头为例，前 4 字节是 `01 00 00 00`，说明这是 `PT_LOAD`。接着的 `05 00 00 00` 表示 `R+X`。 [ELF64 程序头布局](https://gabi.xinuos.com/elf/07-pheader.html)

| 加载段 | `p_offset` | 内存起点 | `p_filesz` | `p_memsz` | 权限 |
| --- | --- | --- | ---: | ---: | --- |
| `.text` 和 `.rodata` | `0x1000` | `0x80200000` | `0x68` | `0x68` | `R+X` |
| `.bss`，本例用于启动栈 | `0x1000` | `0x80201000` | `0` | `0x1000` | `R+W` |

第一个段把文件从 `0x1000` 起的 `0x68` 字节复制到内存 `0x80200000`。例如，`.rodata` 的文件偏移是 `0x1058`，它在段内的偏移就是 `0x1058 - 0x1000 = 0x58`，对应内存地址 `0x80200058`。

第二个段的 `p_filesz` 是 `0`，所以同一个文件偏移在这里对应零个待读取字节。`PT_LOAD` 要将内存中超出 `p_filesz` 的部分清零，因此内存范围 `[0x80201000, 0x80202000)` 共 4 KiB，全由加载器清零。`__stack_top` 就是末端地址 `0x80202000`，启动汇编把 `sp` 设到那里，栈向低地址增长。 [PT_LOAD 的文件大小与内存大小](https://gabi.xinuos.com/elf/07-pheader.html) · [启动汇编](../../src/arch/riscv/boot.S)

## 用节头和符号核对链接脚本

`readelf -SW` 给出每个节的 `Address`（运行地址）、`Off`（文件偏移）和 `Size`（字节数）。`readelf -lW` 末尾的 `Section to Segment mapping` 显示哪些节归入同一个段。

| 节 | 在本内核中的用途 |
| --- | --- |
| `.text` | 存放指令。链接脚本把输入节 `.text.boot` 放在最前面，所以 `_start` 就在 `0x80200000`。 [链接脚本](../../src/arch/riscv/kernel.ld) |
| `.rodata` | 存放问候语等只读数据。本次构建位于 `0x80200058`。 |
| `.data` | 链接脚本为有初值的可写数据提供位置。本次构建没有对应的输入数据，`readelf` 因此没有列出这个节。 |
| `.bss` | 以 `SHT_NOBITS` 表示只占内存的内容。本次构建在这里预留启动栈。 |
| `.symtab`、`.strtab`、`.shstrtab` | 分别存放符号记录、符号名字符串和节名字符串。节头的 `sh_name` 是节名在 `.shstrtab` 中的偏移。 |
| `.debug_*` | 存放源码位置、类型等调试信息，供调试器使用。 |

`SHT_NOBITS` 的 `sh_size` 可以大于零。例如本次构建的 `.bss` 标出 `Size = 0x1000`、`Off = 0x2000`，这些字段描述内存大小和概念上的文件位置。实际装载应查看对应的 `PT_LOAD`。 [节类型与字段](https://gabi.xinuos.com/elf/03-sheader.html)

## ELF 如何进入我们的内核

运行项目的 `run.sh` 或 `run.ps1` 时，QEMU 的 RISC-V `virt` 启动路径读取内核 ELF 的加载段，并把镜像的最低加载地址交给 OpenSBI 作为下一阶段地址。在当前链接布局中，最低加载地址、ELF 的 `e_entry` 和 `_start` 恰好都是 `0x80200000`。OpenSBI 随后以 S-mode 进入 `_start`，由启动汇编设置栈，再调用 `kernel_main`。 [QEMU virt 启动选项](https://www.qemu.org/docs/master/system/riscv/virt.html#boot-options) · [QEMU RISC-V ELF 加载实现](https://github.com/qemu/qemu/blob/master/hw/riscv/boot.c)

```bash
riscv64-unknown-elf-objdump -d --disassemble=_start build/kernel.elf
./run.sh
```

```powershell
riscv64-unknown-elf-objdump.exe -d --disassemble=_start .\build\kernel.elf
.\run.ps1
```

把反汇编中的 `<_start>` 地址与 OpenSBI 输出的 `Next Address` 对照，再用 `readelf -sW` 找到 `__stack_top`。这样可以把文件里的入口、固件的跳转目标和启动代码使用的栈地址连起来。

## 手动解析一次程序头

在 Linux 上用以下 Python 代码直接从小端 ELF64 样本中读出第一个 `PT_LOAD` 的文件偏移和文件大小。

```bash
python3 - <<'PY'
from pathlib import Path
from struct import unpack_from

elf = Path("build/kernel.elf").read_bytes()
phoff, = unpack_from("<Q", elf, 0x20)
phentsize, phnum = unpack_from("<HH", elf, 0x36)

for index in range(phnum):
    at = phoff + index * phentsize
    segment_type, = unpack_from("<I", elf, at)
    if segment_type == 1:
        offset, = unpack_from("<Q", elf, at + 0x08)
        filesz, = unpack_from("<Q", elf, at + 0x20)
        print(f"Program header at 0x{at:X}, p_offset=0x{offset:X}, p_filesz=0x{filesz:X}")
        break
PY
```

在 Windows 上可以用以下 PowerShell 代码解析同一个小端 ELF64 样本。

```powershell
$elf = [IO.File]::ReadAllBytes((Resolve-Path '.\build\kernel.elf').Path)
$phoff = [int][BitConverter]::ToUInt64($elf, 0x20)
$phentsize = [BitConverter]::ToUInt16($elf, 0x36)
$phnum = [BitConverter]::ToUInt16($elf, 0x38)

for ($i = 0; $i -lt $phnum; $i++) {
    $at = $phoff + $i * $phentsize
    if ([BitConverter]::ToUInt32($elf, $at) -eq 1) {
        $offset = [BitConverter]::ToUInt64($elf, $at + 0x08)
        $filesz = [BitConverter]::ToUInt64($elf, $at + 0x20)
        'Program header at 0x{0:X}, p_offset=0x{1:X}, p_filesz=0x{2:X}' -f $at, $offset, $filesz
        break
    }
}
```

本次构建得到 `Program header at 0x78, p_offset=0x1000, p_filesz=0x68`。练习时可去掉 `break`，再读出第二个段的 `p_memsz`，对照 `readelf -lW` 的输出。

编写可读取不同 ELF 文件的解析器时，先验证魔数、位宽、字节序和头部长度，再检查表的偏移、项长和项数。验证段的文件范围时，先检查 `p_offset <= 文件长度`，再检查 `p_filesz <= 文件长度 - p_offset`，避免直接相加造成整数溢出。接着确认 `p_filesz <= p_memsz` 和目标地址范围。通用解析器还要按 ELF 规范处理扩展编号。 [ELF 文件头与扩展编号](https://gabi.xinuos.com/elf/02-eheader.html) · [程序头规范](https://gabi.xinuos.com/elf/07-pheader.html)
