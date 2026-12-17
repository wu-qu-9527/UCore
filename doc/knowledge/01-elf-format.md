# ELF 格式解析：从 print_a.elf 到用户内存

[print_a.c](../../usr/print_a.c) 中有两个可写的全局变量。一个是初值为 10000 的计数器，另一个是初值为零的标记。

```c
static volatile unsigned int remaining = 10000;
static volatile unsigned char marker;
```

它们合计占 5 字节，为什么 ELF 的可写段只有 4 字节需要从文件读取？下面用 `build/usr/print_a.elf` 逐步找出这 4 字节的位置、第五个字节的来源，以及 CPU 从哪里开始执行。

## 在本机查看用户 ELF

在 Linux 上从仓库根目录执行下面的命令。示例数值取自一次用户程序构建。改动字符串、编译选项或工具链后，尺寸和文件偏移可能随之变化。

```bash
. ./env.sh
./build.sh
riscv64-unknown-elf-readelf -h  build/usr/print_a.elf
riscv64-unknown-elf-readelf -lW build/usr/print_a.elf
riscv64-unknown-elf-readelf -SW build/usr/print_a.elf
riscv64-unknown-elf-readelf -sW build/usr/print_a.elf
```

在 Windows 上从仓库根目录运行对应的 PowerShell 命令。

```powershell
. .\env.ps1
.\build.ps1
riscv64-unknown-elf-readelf.exe -h  .\build\usr\print_a.elf
riscv64-unknown-elf-readelf.exe -lW .\build\usr\print_a.elf
riscv64-unknown-elf-readelf.exe -SW .\build\usr\print_a.elf
riscv64-unknown-elf-readelf.exe -sW .\build\usr\print_a.elf
```

| 结构 | 工具选项 | 从中读取的信息 |
| --- | --- | --- |
| ELF header（文件头） | `-h` | 文件类型、架构、入口地址、两张表的位置和项数 |
| Program header table（程序头表） | `-lW` | 段（segment）的文件范围、内存范围和权限 |
| Section header table（节头表） | `-SW` | 节（section）的名字、类型、地址和大小 |
| Symbol table（符号表） | `-sW` | `user_main`、`remaining`、`marker` 等符号的值 |

链接器按节组织代码和数据，加载器按 `PT_LOAD` 段建立运行时的内存布局。一个段可以包含多个节。本例中，链接器把 `.data` 和 `.bss` 放入同一个可写段。 [程序头与段](https://gabi.xinuos.com/elf/07-pheader.html) · [节头与节](https://gabi.xinuos.com/elf/03-sheader.html)

## 从字节读出 ELF 文件头

在 Linux 上用 `od -Ax -tx1 -N 64 build/usr/print_a.elf` 查看开头 64 字节。在 Windows 上用 `Format-Hex -LiteralPath .\build\usr\print_a.elf` 查看文件。开头 64 字节如下，左列是从文件起始位置算起的十六进制偏移。

```text
0000  7F 45 4C 46 02 01 01 00 00 00 00 00 00 00 00 00
0010  02 00 F3 00 01 00 00 00 4C 01 01 00 00 00 00 00
0020  40 00 00 00 00 00 00 00 88 5C 00 00 00 00 00 00
0030  01 00 00 00 40 00 38 00 04 00 40 00 11 00 10 00
```

前 16 字节称为 `e_ident`。`7F 45 4C 46` 是 ELF 魔数，紧随其后的 `02` 表示 ELF64，`01` 表示小端序。小端序把整数的低位字节放在较小的文件偏移处。例如，偏移 `0x18` 的 `4C 01 01 00 00 00 00 00` 解码后是 `0x1014C`。 [ELF 文件标识与字节序](https://gabi.xinuos.com/elf/02-eheader.html)

| 文件偏移 | 字段 | 字节数 | 本次构建的值和含义 |
| --- | --- | ---: | --- |
| `0x10` | `e_type` | 2 | `2`，`ET_EXEC` 可执行文件 |
| `0x12` | `e_machine` | 2 | `0xF3`，RISC-V |
| `0x14` | `e_version` | 4 | `1`，当前 ELF 格式版本 |
| `0x18` | `e_entry` | 8 | `0x1014C`，ELF 记录的入口地址 |
| `0x20` | `e_phoff` | 8 | `0x40`，程序头表的文件偏移 |
| `0x28` | `e_shoff` | 8 | `0x5C88`，节头表的文件偏移 |
| `0x30` | `e_flags` | 4 | `0x1`，RVC 标志和软浮点 ABI |
| `0x34` | `e_ehsize` | 2 | `0x40`，ELF 文件头大小为 64 字节 |
| `0x36` | `e_phentsize` | 2 | `0x38`，每个程序头占 56 字节 |
| `0x38` | `e_phnum` | 2 | `4` 个程序头，其中 3 个是加载段 |
| `0x3A` | `e_shentsize` | 2 | `0x40`，每个节头占 64 字节 |
| `0x3C` | `e_shnum` | 2 | `17` 个节头 |
| `0x3E` | `e_shstrndx` | 2 | `16`，节名字符串表的节头索引 |

这些偏移按 ELF64 文件头布局计算。RISC-V 的机器编号和 `e_flags` 由处理器 ABI 定义。 [ELF 文件头字段](https://gabi.xinuos.com/elf/02-eheader.html) · [RISC-V ELF ABI](https://riscv-non-isa.github.io/riscv-elf-psabi-doc/#elf-object-files)

## 从程序头还原内存布局

程序头表的第 `i` 项位于 `e_phoff + i × e_phentsize`，从 `i = 0` 开始。本例有 4 个程序头，表占用文件区间 `[0x40, 0x120)`。第一项是 RISC-V 属性信息，UCore 跳过它。其余三项是 `PT_LOAD`。 [程序头格式](https://gabi.xinuos.com/elf/07-pheader.html)

| 程序头内偏移 | ELF64 字段 | 作用 |
| --- | --- | --- |
| `+0x00` | `p_type` | 段类型，`1` 表示 `PT_LOAD` |
| `+0x04` | `p_flags` | 段权限，`R=4`、`W=2`、`X=1` |
| `+0x08` | `p_offset` | 段内容的文件起始偏移 |
| `+0x10` | `p_vaddr` | 段的运行时虚拟地址 |
| `+0x18` | `p_paddr` | 物理地址字段，本例与 `p_vaddr` 相同，UCore 从页池另行分配物理页 |
| `+0x20` | `p_filesz` | 段占用的文件字节数 |
| `+0x28` | `p_memsz` | 段占用的内存字节数 |
| `+0x30` | `p_align` | 段的对齐要求，本实验的加载段为 `0x1000` |

前两项字段各占 4 字节，其余各占 8 字节。以文件偏移 `0x78` 的程序头为例，前 4 字节是 `01 00 00 00`，说明这是 `PT_LOAD`。接着的 `05 00 00 00` 表示 `R+X`。 [ELF64 程序头布局](https://gabi.xinuos.com/elf/07-pheader.html)

下面把 `readelf -lW` 的程序头和末尾的 `Section to Segment mapping` 合在一起。**程序头的位置**告诉我们去哪里读描述信息，**`p_offset`** 告诉我们去哪里读段内容。

| 索引 | 程序头位置 | 包含的节 | `p_offset` | `p_vaddr` | `p_filesz` | `p_memsz` | 权限 |
| ---: | --- | --- | --- | --- | ---: | ---: | --- |
| 1 | `0x78` | `.text` | `0x1000` | `0x10000` | `0x1F2` | `0x1F2` | RX |
| 2 | `0xB0` | `.rodata` | `0x2000` | `0x11000` | `0x2` | `0x2` | R |
| 3 | `0xE8` | `.data`、`.bss` | `0x3000` | `0x12000` | `0x4` | `0x5` | RW |

### 手算可写段的 5 个字节

第 3 号程序头位于 `0x40 + 3 × 0x38 = 0xE8`。用 `od -Ax -tx1 -j 232 -N 56 build/usr/print_a.elf` 读出这 56 字节。

```text
0000e8  01 00 00 00 06 00 00 00 00 30 00 00 00 00 00 00
0000f8  00 20 01 00 00 00 00 00 00 20 01 00 00 00 00 00
000108  04 00 00 00 00 00 00 00 05 00 00 00 00 00 00 00
000118  00 10 00 00 00 00 00 00
```

第一行依次给出段类型 `1`、权限 `6 = 4 + 2`（可读写）和文件偏移 `0x3000`。第二行的两个地址都是 `0x12000`。第三行给出 `p_filesz = 4` 和 `p_memsz = 5`。最后一行表示按 `0x1000` 对齐。

```text
文件偏移        0x3000  0x3001  0x3002  0x3003
文件中的字节       10      27      00      00
                   ↓       ↓       ↓       ↓     补零
用户内存中的字节   10      27      00      00      00
虚拟地址       0x12000 0x12001 0x12002 0x12003 0x12004
               └──────── remaining ──────────┘  marker
```

按小端序读出 `10 27 00 00`，得到 `0x2710 = 10000`，正好是 `remaining` 的初值。`marker` 位于段内偏移 4，已经超出文件提供的区间 `[0, 4)`，仍在内存区间 `[0, 5)` 内。ELF 要求这部分清零。UCore 分配的物理页已经清零，只需复制前 4 字节。 [PT_LOAD 的文件大小与内存大小](https://gabi.xinuos.com/elf/07-pheader.html) · [逐页装载](../../src/address_space.c)

这里有三个不同的大小。文件提供 **4 字节**，段要求 **5 字节**，Sv39 实际映射 **4096 字节**。同一页剩余的 4091 字节也为零，但不计入 `p_memsz`。

## 用节头和符号核对源码

在 `readelf -sW` 中找到符号，按 `Ndx` 查 `readelf -SW` 中同编号的节。下表的大小以字节为单位。

| 符号 | `Value`（用户虚拟地址） | `Size` | `Ndx` | 节与类型 | 含义 |
| --- | --- | ---: | ---: | --- | --- |
| `user_main` | `0x1014C` | 166 | 1 | `.text` · `PROGBITS` | 用户程序入口函数 |
| `symbol` | `0x11000` | 2 | 2 | `.rodata` · `PROGBITS` | 字符串 `"A"`，字节为 `41 00` |
| `remaining` | `0x12000` | 4 | 3 | `.data` · `PROGBITS` | 倒计数初值 10000 |
| `marker` | `0x12004` | 1 | 4 | `.bss` · `NOBITS` | 初值为零的标记 |

`.bss` 的节头虽然列出 `Off = 0x3004`、`Size = 1`，但 `SHT_NOBITS` 只描述内存空间。即使文件偏移 `0x3004` 碰巧是零，也不能从那里读取 `marker` 的初值。 [节类型与字段](https://gabi.xinuos.com/elf/03-sheader.html)

`.symtab` 存符号记录，`.strtab` 存符号名，`.shstrtab` 存节名，`.debug_*` 提供调试信息。它们都在三个加载段之外。UCore 只需文件头和程序头表就能确定入口及装载范围。

### 从入口虚拟地址反查文件偏移

[用户链接脚本](../../usr/app.ld) 用 `ENTRY(user_main)` 指定入口。文件头的 `e_entry = 0x1014C` 落在第一个段内，距离段首还有 `0x14C` 字节。对来自文件的字节，可用下面的公式换算。

```text
段内偏移 = 虚拟地址 - p_vaddr = 0x1014C - 0x10000 = 0x14C
文件偏移 = p_offset + 段内偏移 = 0x1000 + 0x14C = 0x114C
```

只有当 `0 ≤ 段内偏移 < p_filesz` 时，换算出的文件偏移才有效。可以用下面两条命令核对入口处的第一条指令。

```bash
od -Ax -tx1 -j 4428 -N 4 build/usr/print_a.elf
riscv64-unknown-elf-objdump -d --disassemble=user_main build/usr/print_a.elf
```

文件中的 `17 27 00 00` 对应反汇编的 `00002717`。前两条指令就用到了刚才找到的可写段。

```text
1014c: 00002717    auipc a4,0x2
10150: eb472703    lw    a4,-332(a4)  # 12000 <remaining>
```

第一条把当前指令地址加上 `0x2000`，得到 `0x1214C`。第二条从 `0x1214C - 332 = 0x12000` 读取 4 字节，取到计数器初值。

## ELF 如何进入我们的内核

QEMU 加载的是 `build/kernel.elf`，OpenSBI 将控制权交给内核入口 `_start`。本项目的内核入口为 `0x80200000`。 [内核启动流程](02-opensbi-kernel.md)

用户程序走另一条路径。[嵌入汇编](../../src/user_images.S) 用 `.incbin` 将完整的 `print_a.elf` 放进内核只读数据。[解析器](../../src/user_apps.c) 从该文件起点计算偏移，[地址空间模块](../../src/address_space.c) 为三个段各分配一页，另分配一页用户栈。[任务管理器](../../src/task.c) 记录 `e_entry`，首次运行时从 `0x1014C` 进入用户态。栈顶 `0x40000000` 由 [用户地址布局](../../src/user_layout.h) 指定。详见 [独立用户态 ELF 的构建与装载](08-user-app-elf-loading.md)。

## 用脚本核对三个加载段

在 Linux 上用以下 Python 代码直接从小端 ELF64 样本中读出所有 `PT_LOAD` 的文件范围和内存大小。

```bash
python3 - <<'PY'
from pathlib import Path
from struct import unpack_from

elf = Path("build/usr/print_a.elf").read_bytes()
phoff, = unpack_from("<Q", elf, 0x20)
phentsize, phnum = unpack_from("<HH", elf, 0x36)

for index in range(phnum):
    at = phoff + index * phentsize
    kind, flags, offset, va, _, filesz, memsz, _ = unpack_from("<II6Q", elf, at)
    if kind == 1:
        print(f"PH@{at:#x} off={offset:#x} va={va:#x} flags={flags} "
              f"copy={filesz} zero={memsz - filesz}")
PY
```

在 Windows 上可以用以下 PowerShell 代码解析同一个小端 ELF64 样本。

```powershell
$elf = [IO.File]::ReadAllBytes((Resolve-Path '.\build\usr\print_a.elf').Path)
$phoff = [int][BitConverter]::ToUInt64($elf, 0x20)
$phentsize = [BitConverter]::ToUInt16($elf, 0x36)
$phnum = [BitConverter]::ToUInt16($elf, 0x38)

for ($i = 0; $i -lt $phnum; $i++) {
    $at = $phoff + $i * $phentsize
    if ([BitConverter]::ToUInt32($elf, $at) -eq 1) {
        $offset = [BitConverter]::ToUInt64($elf, $at + 0x08)
        $flags = [BitConverter]::ToUInt32($elf, $at + 0x04)
        $va = [BitConverter]::ToUInt64($elf, $at + 0x10)
        $filesz = [BitConverter]::ToUInt64($elf, $at + 0x20)
        $memsz = [BitConverter]::ToUInt64($elf, $at + 0x28)
        'PH@0x{0:x} off=0x{1:x} va=0x{2:x} flags={3} copy={4} zero={5}' -f $at, $offset, $va, $flags, $filesz, ($memsz - $filesz)
    }
}
```

本次构建的结果如下。`copy` 和 `zero` 分别是段内要复制和补零的字节数，均为十进制。

```text
PH@0x78 off=0x1000 va=0x10000 flags=5 copy=498 zero=0
PH@0xb0 off=0x2000 va=0x11000 flags=4 copy=2 zero=0
PH@0xe8 off=0x3000 va=0x12000 flags=6 copy=4 zero=1
```

编写可读取不同 ELF 文件的解析器时，先验证魔数、位宽、字节序和头部长度，再检查表的偏移、项长和项数。验证段的文件范围时，先检查 `p_offset <= 文件长度`，再检查 `p_filesz <= 文件长度 - p_offset`，避免直接相加造成整数溢出。接着确认 `p_filesz <= p_memsz` 和目标地址范围。通用解析器还要按 ELF 规范处理扩展编号。 [ELF 文件头与扩展编号](https://gabi.xinuos.com/elf/02-eheader.html) · [程序头规范](https://gabi.xinuos.com/elf/07-pheader.html)
