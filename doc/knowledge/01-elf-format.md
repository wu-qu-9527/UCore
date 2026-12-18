# ELF 格式解析：从文件字节到用户内存

本文以 `build/usr/print_a.elf` 为例，说明 ELF64 的文件头、程序头、节和段，并给出一个安全解析器的完整实现逻辑。读完本文，应能实现与 [`user_app_parse()`](../../src/user_apps.c) 等价的代码：从内存中的 ELF 文件提取入口和 `PT_LOAD` 段，检查所有文件范围，再把结果交给装载器建立用户地址空间。

本文把两类规则分开说明：

- **ELF 通用规则**来自 [ELF gABI](https://gabi.xinuos.com/) 和处理器 ABI，适用于其他 ELF64 文件。
- **UCore 装载策略**是当前内核对输入的额外限制，例如固定用户地址窗口、最多 8 个装载段和禁止 W+X。通用 ELF 库不会自动执行这些项目策略。

## 1. ELF 文件的整体结构

ELF（Executable and Linkable Format）同时服务于链接和装载。链接器主要按**节（section）**组织输入，装载器主要按**段（segment）**建立内存映射。

| 结构 | 由什么描述 | 典型内容 | UCore 装载是否读取 |
| --- | --- | --- | --- |
| ELF 文件头 | 文件起始的固定布局 | 位宽、字节序、架构、入口、两张表的位置 | 读取 |
| 程序头表 | ELF 头中的 `e_phoff`、`e_phnum` | 各段的文件范围、虚拟地址、大小和权限 | 读取 |
| 节头表 | ELF 头中的 `e_shoff`、`e_shnum` | `.text`、`.data`、`.symtab` 等节的信息 | 装载时不读取 |
| 符号表 | `SHT_SYMTAB` 类型的节 | 函数和变量的名字、地址、大小 | 仅用于调试和核对 |

一个 `PT_LOAD` 段可以包含多个节。例如，当前链接脚本把 `.data` 和 `.bss` 放进同一个可写段。反过来，符号表、字符串表和调试节通常不属于任何装载段。

下面是一个常见布局。除了 ELF 头位于文件起点外，其他区域不要求严格按图示顺序排列，解析时必须使用文件头记录的偏移，不能猜测位置。

```text
文件偏移 0
    │
    ├─ ELF64 文件头，64 字节
    │    ├─ e_phoff ──────────────┐
    │    └─ e_shoff ───────────┐  │
    ├─ 其他数据                │  │
    ├─ 程序头表 <──────────────┼──┘
    │    ├─ 程序头 0           │
    │    ├─ 程序头 1 ──────┐   │
    │    └─ ...            │   │
    ├─ 各段和节的文件内容 <─┘   │
    ├─ 节头表 <─────────────────┘
    └─ 文件末尾
```

解析和装载所需的基本关系是：

```text
ELF 字节缓冲区
    → 校验文件头
    → 校验并遍历程序头表
    → 得到入口 e_entry 和若干 PT_LOAD 段
    → 每段复制 p_filesz 字节
    → 将 p_memsz - p_filesz 的尾部补零
    → 按 p_flags 建立映射
    → 从 e_entry 开始执行
```

## 2. 查看真实文件

在 Linux 上从仓库根目录执行：

```bash
. ./env.sh
./build.sh
riscv64-unknown-elf-readelf -h  build/usr/print_a.elf
riscv64-unknown-elf-readelf -lW build/usr/print_a.elf
riscv64-unknown-elf-readelf -SW build/usr/print_a.elf
riscv64-unknown-elf-readelf -sW build/usr/print_a.elf
```

Windows PowerShell 对应命令为：

```powershell
. .\env.ps1
.\build.ps1
riscv64-unknown-elf-readelf.exe -h  .\build\usr\print_a.elf
riscv64-unknown-elf-readelf.exe -lW .\build\usr\print_a.elf
riscv64-unknown-elf-readelf.exe -SW .\build\usr\print_a.elf
riscv64-unknown-elf-readelf.exe -sW .\build\usr\print_a.elf
```

| 工具选项 | 查看内容 |
| --- | --- |
| `-h` | ELF 文件头 |
| `-lW` | 程序头和段到节的映射 |
| `-SW` | 节头表 |
| `-sW` | 符号表 |

本文的具体数值取自当前一次构建。修改源码、链接脚本或工具链后，入口、文件偏移、大小和节数量可能变化，应以重新执行的 `readelf` 输出为准。

## 3. ELF64 文件头

### 3.1 `e_ident`：先确定能否按 ELF64 解码

ELF64 文件头固定为 64 字节，前 16 字节是 `e_ident`。

| 文件偏移 | 字段或常量 | 字节数 | 含义 |
| --- | --- | ---: | --- |
| `0x00` | `e_ident[EI_MAG0..EI_MAG3]` | 4 | `7F 45 4C 46`，即 `\x7fELF` |
| `0x04` | `e_ident[EI_CLASS]` | 1 | `ELFCLASS64 = 2` 表示 ELF64 |
| `0x05` | `e_ident[EI_DATA]` | 1 | `ELFDATA2LSB = 1` 表示小端，`ELFDATA2MSB = 2` 表示大端 |
| `0x06` | `e_ident[EI_VERSION]` | 1 | 标识版本，`EV_CURRENT = 1` |
| `0x07` | `e_ident[EI_OSABI]` | 1 | OS/ABI 标识；System V 为 0 |
| `0x08` | `e_ident[EI_ABIVERSION]` | 1 | ABI 版本 |
| `0x09` | `e_ident[EI_PAD]` 起 | 7 | 保留填充 |

解析器必须先检查文件至少有 64 字节，再检查魔数、位宽和字节序。不能先按 `Elf64_Ehdr` 读取整个文件，再根据 `EI_CLASS` 判断它是不是 ELF64。

小端序把整数的最低有效字节放在较小的文件偏移。例如：

```text
文件字节：4C 01 01 00 00 00 00 00
uint64_t：0x000000000001014C = 0x1014C
```

ELF32 使用不同的字段宽度和结构大小，不能把本文的 ELF64 偏移直接套到 ELF32 上。UCore 当前只接受 ELF64、小端文件。

### 3.2 文件头的其余字段

下表给出每个字段在 ELF64 文件中的绝对偏移。所有范围均从文件起始位置计算。

| 文件偏移 | 字段 | 字节数 | 含义及 UCore 检查 |
| --- | --- | ---: | --- |
| `0x00` | `e_ident` | 16 | 上表所述的标识信息 |
| `0x10` | `e_type` | 2 | 文件类型；UCore 要求 `ET_EXEC = 2` |
| `0x12` | `e_machine` | 2 | 目标架构；UCore 要求 `EM_RISCV = 243 = 0xF3` |
| `0x14` | `e_version` | 4 | ELF 版本；UCore 要求 `EV_CURRENT = 1` |
| `0x18` | `e_entry` | 8 | 用户程序入口虚拟地址；遍历段后继续检查 |
| `0x20` | `e_phoff` | 8 | 程序头表的文件偏移；UCore 要求不小于 64 且表完整位于文件内 |
| `0x28` | `e_shoff` | 8 | 节头表的文件偏移；装载器不使用 |
| `0x30` | `e_flags` | 4 | 处理器特定标志；RISC-V 用它记录 RVC、浮点 ABI 等信息 |
| `0x34` | `e_ehsize` | 2 | ELF 头大小；UCore 要求恰好为 64 |
| `0x36` | `e_phentsize` | 2 | 每个程序头的字节数；UCore 要求恰好为 56 |
| `0x38` | `e_phnum` | 2 | 程序头项数；与 `e_phoff` 一起检查表范围 |
| `0x3A` | `e_shentsize` | 2 | 每个节头的字节数，ELF64 通常为 64 |
| `0x3C` | `e_shnum` | 2 | 节头项数 |
| `0x3E` | `e_shstrndx` | 2 | 节名字符串表所在的节索引 |

`e_ident[EI_VERSION]` 和 `e_version` 是两个不同位置的字段，当前解析器都要求为 `EV_CURRENT`。

当前两个用户程序由同一套 RISC-V 工具链构建，`user_app_parse()` 没有进一步检查 `e_flags`。如果以后接受外部程序，还应按 [RISC-V ELF ABI](https://riscv-non-isa.github.io/riscv-elf-psabi-doc/#elf-object-files) 检查指令集和浮点 ABI 是否匹配。

## 4. 程序头表与装载段

### 4.1 表的位置和 ELF64 项布局

第 `i` 个程序头的文件偏移为：

```text
ph_at(i) = e_phoff + i × e_phentsize
```

UCore 已要求 `e_phentsize == sizeof(Elf64_Phdr) == 56`，所以也可以写成 `e_phoff + i × 56`。在做这项乘法之前，必须先证明整个表没有越界，方法见 [5.2](#52-先检查表范围再做加法或乘法)。

每个 ELF64 程序头占 56 字节，字段相对于该程序头起点的偏移如下。

| 项内偏移 | 字段 | 字节数 | 含义 |
| --- | --- | ---: | --- |
| `+0x00` | `p_type` | 4 | 段类型 |
| `+0x04` | `p_flags` | 4 | 权限位：`PF_R = 4`、`PF_W = 2`、`PF_X = 1` |
| `+0x08` | `p_offset` | 8 | 段文件内容的起始偏移 |
| `+0x10` | `p_vaddr` | 8 | 段在用户虚拟地址空间中的起始地址 |
| `+0x18` | `p_paddr` | 8 | 物理地址字段；UCore 从页池分配物理页，因此忽略它 |
| `+0x20` | `p_filesz` | 8 | 文件中实际提供的字节数 |
| `+0x28` | `p_memsz` | 8 | 段在内存中占用的字节数 |
| `+0x30` | `p_align` | 8 | 对齐要求 |

常见类型包括：

| 常量 | 值 | 用途 |
| --- | ---: | --- |
| `PT_NULL` | 0 | 空项 |
| `PT_LOAD` | 1 | 需要装入内存的段 |
| `PT_DYNAMIC` | 2 | 动态链接信息 |
| `PT_INTERP` | 3 | 动态解释器路径 |
| `PT_NOTE` | 4 | 注记信息 |
| `PT_PHDR` | 6 | 程序头表自身的位置 |
| `PT_TLS` | 7 | 线程局部存储模板 |
| `PT_RISCV_ATTRIBUTES` | `0x70000003` | RISC-V 属性；当前本地常量名为 `ELF_SEGMENT_RISCV_ATTRIBUTES` |

通用工具可以跳过与当前任务无关的程序头。UCore 的策略更严格：跳过 RISC-V 属性项，处理 `PT_LOAD`，拒绝其他类型。这样，需要动态解释器或其他装载语义的文件不会被误当成当前支持的静态程序。

### 4.2 `p_filesz` 与 `p_memsz`：为什么 BSS 不占文件内容

一个装载段同时描述两个区间：

```text
文件区间：[p_offset, p_offset + p_filesz)
内存区间：[p_vaddr, p_vaddr + p_memsz)
```

对有效的 `PT_LOAD`，首先要求：

```text
p_filesz <= p_memsz
[p_offset, p_offset + p_filesz) 完整位于 ELF 文件内
```

装载时：

1. 从 `elf + p_offset` 复制 `p_filesz` 字节到 `p_vaddr`。
2. 将 `[p_vaddr + p_filesz, p_vaddr + p_memsz)` 清零。
3. 不读取 `p_memsz` 所暗示的额外文件字节。

因此：

- `p_filesz == p_memsz`：整个段都来自文件。
- `p_filesz < p_memsz`：尾部是零初始化内容，典型来源是 `.bss`。
- `p_filesz == 0 && p_memsz > 0`：整个段都补零，合法。
- `p_filesz > p_memsz`：文件内容无法放入目标段，拒绝。
- `p_filesz == 0 && p_memsz == 0`：空段；UCore 跳过。

虚拟地址和文件偏移只在文件支持的区域内互相换算：

```text
segment_delta = virtual_address - p_vaddr
file_offset   = p_offset + segment_delta
```

只有 `0 <= segment_delta < p_filesz` 时，`file_offset` 才指向真实文件内容。若 `segment_delta` 位于 `[p_filesz, p_memsz)`，该地址对应的是零，而不是文件中的某个字节。

### 4.3 权限和对齐

`p_flags` 是位掩码，不是互斥枚举：

```text
PF_R = 4    可读
PF_W = 2    可写
PF_X = 1    可执行
```

UCore 只接受 `R`、`R|X`、`R|W` 三种精确组合，拒绝 W+X、只写、只执行以及带其他未知位的组合。地址空间模块再把它们转换成 Sv39 页权限。

ELF 对 `p_align` 的要求是：

- 0 或 1 表示没有额外对齐约束。
- 其他值必须是 2 的幂。
- 应满足 `p_vaddr % p_align == p_offset % p_align`。

UCore 还额外要求每个非空装载段的 `p_vaddr` 按 4 KiB 页对齐，段按地址升序出现，并且任意两段不占同一页。

## 5. 写出安全的解析代码

### 5.1 输入、输出和基本工具

解析器接收一个字节缓冲区和明确的长度：

```c
const unsigned char *elf;
size_t size;
```

UCore 的输出包含入口和段列表。每个段保存目标虚拟地址、指向原 ELF 缓冲区的文件内容指针、`filesz`、`memsz` 和权限，定义见 [`src/user_apps.h`](../../src/user_apps.h)。解析阶段不分配用户页。

项目使用 [`third_party/musl/elf.h`](../../third_party/musl/elf.h) 中的 `Elf64_Ehdr`、`Elf64_Phdr` 和标准常量，并用静态断言确认布局：

```c
_Static_assert(sizeof(Elf64_Ehdr) == 64, "Invalid ELF64 header layout");
_Static_assert(sizeof(Elf64_Phdr) == 56, "Invalid ELF64 program header layout");
```

嵌入的 ELF 起点不保证自然对齐，因此使用 `memcpy()` 读取结构：

```c
Elf64_Ehdr header;
Elf64_Phdr segment;
memcpy(&header, elf, sizeof(header));
memcpy(&segment, elf + ph_at, sizeof(segment));
```

这样既避免未对齐访问，也避免违反 C 的有效类型规则。直接把 `elf` 强制转换为 `Elf64_Ehdr *` 可能在对齐要求严格的架构上出错。

结构复制还隐含一个前提：运行解析器的 CPU 与文件使用相同的字节序。UCore 运行在小端 RV64 上，并且已经拒绝非 `ELFDATA2LSB` 文件。跨字节序的通用解析器必须逐字段做字节交换，或直接按字节解码整数。

### 5.2 先检查表范围，再做加法或乘法

不可信文件中的偏移和大小可能接近 `UINT64_MAX`。下面的写法可能因整数回绕而错误地通过检查：

```c
/* 不要用它验证不可信输入。 */
if (offset + length <= size) { /* ... */ }
```

在 RV64 上，可以使用减法式检查：

```c
static bool range_in_file(uint64_t offset, uint64_t length, size_t size)
{
    return offset <= (uint64_t)size && length <= (uint64_t)size - offset;
}
```

`&&` 的短路保证只有 `offset <= size` 时才计算 `size - offset`。这个检查同时允许“位于文件末尾的零字节区间”，即 `offset == size && length == 0`。

程序头表也应避免直接计算 `e_phoff + e_phnum * e_phentsize`。UCore 在确认 `e_phentsize == 56` 后执行：

```c
if (header.e_phoff < sizeof(Elf64_Ehdr) ||
    header.e_phoff > size ||
    header.e_phnum > (size - header.e_phoff) / sizeof(Elf64_Phdr)) {
    return false;
}
```

三个条件依次保证：

1. 表不与当前布局中的 ELF 头重叠。
2. `size - e_phoff` 不会下溢。
3. `e_phnum` 个完整表项都位于文件内，且后续 `e_phoff + i × 56` 不会溢出。

虚拟地址范围使用同样的减法思想。先确认 `vaddr < IMAGE_END`，再检查 `memsz <= IMAGE_END - vaddr`，不要先计算可能溢出的 `vaddr + memsz`。

### 5.3 文件头校验顺序

按下面顺序实现，可以保证每次读取之前都有足够输入：

1. `size >= 64`。
2. 用 `memcpy()` 读出 `Elf64_Ehdr`。
3. 检查 4 字节魔数。
4. 检查 `EI_CLASS == ELFCLASS64`。
5. 检查 `EI_DATA == ELFDATA2LSB`。
6. 检查 `EI_VERSION` 和 `e_version` 都为 `EV_CURRENT`。
7. 检查 `e_type == ET_EXEC`、`e_machine == EM_RISCV`。
8. 检查 `e_ehsize == 64`、`e_phentsize == 56`。
9. 按上一节的方法检查整个程序头表。

这些检查完成后，才能安全地按 `e_phoff`、`e_phnum` 遍历程序头。

### 5.4 遍历段时的 UCore 策略

令：

```text
USER_IMAGE_BASE = 0x10000
USER_IMAGE_SIZE = 0x10000
USER_IMAGE_END  = USER_IMAGE_BASE + USER_IMAGE_SIZE = 0x20000
PAGE_SIZE       = 0x1000
MAX_SEGMENTS    = 8
```

初始化：

- `parsed` 为全零的临时输出，`parsed.entry = e_entry`。
- `next_page = USER_IMAGE_BASE`，表示下一段允许使用的最低地址。
- `executable_entry = false`。

对每个程序头按以下顺序处理：

1. RISC-V 属性项：跳过。
2. 非 `PT_LOAD`：失败。
3. `p_filesz > p_memsz`：失败。
4. `range_in_file(p_offset, p_filesz, size)` 为假：失败。
5. `p_memsz == 0`：跳过，不占段槽位。
6. 已有 8 个非空装载段：失败。
7. `p_vaddr < next_page`：失败。这项同时保证地址升序和页范围不重叠。
8. `p_vaddr >= USER_IMAGE_END`：失败。
9. `p_memsz > USER_IMAGE_END - p_vaddr`：失败，避免地址加法溢出并限制映像窗口。
10. `p_vaddr` 未按 4 KiB 对齐：失败。
11. `p_flags` 不是 `R`、`R|X`、`R|W`：失败。
12. `p_align > 1` 时，检查它是 2 的幂，且 `p_vaddr` 与 `p_offset` 模 `p_align` 同余。
13. 计算 `next_page = align_up(p_vaddr + p_memsz, PAGE_SIZE)`。前面的窗口检查已保证这里的加法安全。
14. 若段含 `PF_X`，且 `e_entry >= p_vaddr`，且 `e_entry - p_vaddr < p_filesz`，设置 `executable_entry = true`。
15. 将段信息追加到 `parsed`。

循环结束后，还要求：

- `executable_entry == true`：入口必须位于可执行段的文件支持区域，不能指向只读数据、可写数据、段外或 BSS。
- `(e_entry & 1) == 0`：当前支持压缩指令的 RISC-V 程序至少按 2 字节对齐。

### 5.5 完整伪代码

下面的伪代码把上述步骤连在一起。`require(condition)` 表示条件不成立时立即返回失败。

```text
function parse_elf(elf, size, output):
    require(size >= 64)

    header = memcpy_from(elf, 64)
    require(header.e_ident[0:4] == ELF_MAGIC)
    require(header.e_ident[EI_CLASS] == ELFCLASS64)
    require(header.e_ident[EI_DATA] == ELFDATA2LSB)
    require(header.e_ident[EI_VERSION] == EV_CURRENT)
    require(header.e_version == EV_CURRENT)
    require(header.e_type == ET_EXEC)
    require(header.e_machine == EM_RISCV)
    require(header.e_ehsize == 64)
    require(header.e_phentsize == 56)
    require(header.e_phoff >= 64)
    require(header.e_phoff <= size)
    require(header.e_phnum <= (size - header.e_phoff) / 56)

    parsed = zero_initialized_image()
    parsed.entry = header.e_entry
    next_page = USER_IMAGE_BASE
    executable_entry = false

    for i in [0, header.e_phnum):
        ph_at = header.e_phoff + i * 56
        ph = memcpy_from(elf + ph_at, 56)

        if ph.p_type == PT_RISCV_ATTRIBUTES:
            continue

        require(ph.p_type == PT_LOAD)
        require(ph.p_filesz <= ph.p_memsz)
        require(range_in_file(ph.p_offset, ph.p_filesz, size))

        if ph.p_memsz == 0:
            continue

        require(parsed.segment_count < 8)
        require(ph.p_vaddr >= next_page)
        require(ph.p_vaddr < USER_IMAGE_END)
        require(ph.p_memsz <= USER_IMAGE_END - ph.p_vaddr)
        require(is_aligned(ph.p_vaddr, PAGE_SIZE))
        require(ph.p_flags == PF_R ||
                ph.p_flags == (PF_R | PF_X) ||
                ph.p_flags == (PF_R | PF_W))

        if ph.p_align > 1:
            require(is_power_of_two(ph.p_align))
            require(ph.p_vaddr % ph.p_align == ph.p_offset % ph.p_align)

        next_page = align_up(ph.p_vaddr + ph.p_memsz, PAGE_SIZE)

        if (ph.p_flags & PF_X) != 0 &&
           header.e_entry >= ph.p_vaddr &&
           header.e_entry - ph.p_vaddr < ph.p_filesz:
            executable_entry = true

        parsed.segments[parsed.segment_count] = {
            vaddr  = ph.p_vaddr,
            data   = elf + ph.p_offset,
            filesz = ph.p_filesz,
            memsz  = ph.p_memsz,
            flags  = ph.p_flags
        }
        parsed.segment_count += 1

    require(executable_entry)
    require((header.e_entry & 1) == 0)

    *output = parsed
    return success
```

注意最后才写 `output`。如果遍历到一半就把临时结果写到调用者输出中，最后一个段损坏时就会留下“部分成功”的映像。UCore 使用局部变量 `parsed`，只有全部检查通过后才执行 `*image = parsed`。

这就是 [`src/user_apps.c`](../../src/user_apps.c) 中 `user_app_parse()` 的核心逻辑。

## 6. 从解析结果建立用户内存

解析器只描述“需要什么”，[`address_space_init()`](../../src/address_space.c) 负责“实际建立映射”。对每个输出段执行：

```text
for offset in [0, segment.memsz)，步长 PAGE_SIZE:
    page = 分配一个已清零的物理页
    按 segment.flags 将 segment.vaddr + offset 映射到 page

    if offset < segment.filesz:
        bytes = min(segment.filesz - offset, PAGE_SIZE)
        从 segment.data + offset 复制 bytes 字节到 page
```

这个算法有三个要点：

- 循环上界是 `p_memsz`，不是 `p_filesz`，否则 BSS 页面不会建立。
- 每页复制的字节数不能超过 `p_filesz` 的剩余量，也不能超过页大小。
- 物理页先清零，所以文件未覆盖的部分自然成为 BSS 和页尾零填充。

三个大小不能混淆。例如 `p_filesz = 4`、`p_memsz = 5`、页大小为 4096 时：

```text
4 字节来自文件 + 1 字节 BSS 补零 + 4091 字节页尾补零 = 一页 4096 字节
```

代码复制完成后，UCore 执行 `fence.i` 同步指令读取，再把 `e_entry` 写入首次进入用户态所需的 `sepc`。这些步骤属于地址空间和任务管理，不再是 ELF 格式解析本身。

## 7. 用 `print_a.elf` 完整走一遍

### 7.1 文件头字节

[`print_a.c`](../../usr/print_a.c) 中有两个可写全局变量：

```c
static volatile unsigned int remaining = 10000;
static volatile unsigned char marker;
```

它们合计占 5 字节，但可写段只有 4 字节需要从文件读取。先用下面的命令查看 ELF 头：

```bash
od -Ax -tx1 -N 64 build/usr/print_a.elf
```

本次构建得到：

```text
000000 7f 45 4c 46 02 01 01 00 00 00 00 00 00 00 00 00
000010 02 00 f3 00 01 00 00 00 4c 01 01 00 00 00 00 00
000020 40 00 00 00 00 00 00 00 20 54 00 00 00 00 00 00
000030 01 00 00 00 40 00 38 00 04 00 40 00 12 00 11 00
```

按第 3 节的字段表解码：

| 字段 | 本次值 | 含义 |
| --- | ---: | --- |
| `e_type` | 2 | `ET_EXEC` |
| `e_machine` | `0xF3` | RISC-V |
| `e_entry` | `0x1014C` | 程序入口 |
| `e_phoff` | `0x40` | 程序头表紧跟 ELF 头 |
| `e_shoff` | `0x5420` | 节头表偏移 |
| `e_flags` | `0x1` | RVC、软浮点 ABI |
| `e_ehsize` | 64 | ELF64 文件头大小 |
| `e_phentsize` | 56 | 程序头大小 |
| `e_phnum` | 4 | 1 个属性项和 3 个装载段 |
| `e_shentsize` | 64 | 节头大小 |
| `e_shnum` | 18 | 节头数量 |
| `e_shstrndx` | 17 | 节名字符串表索引 |

程序头表占用：

```text
[0x40, 0x40 + 4 × 0x38) = [0x40, 0x120)
```

### 7.2 三个装载段

`readelf -lW` 给出以下装载信息：

| 索引 | 程序头位置 | 包含的节 | `p_offset` | `p_vaddr` | `p_filesz` | `p_memsz` | 权限 |
| ---: | --- | --- | ---: | ---: | ---: | ---: | --- |
| 1 | `0x78` | `.text` | `0x1000` | `0x10000` | `0x1E6` | `0x1E6` | R+X |
| 2 | `0xB0` | `.rodata` | `0x2000` | `0x11000` | `0x2` | `0x2` | R |
| 3 | `0xE8` | `.data`、`.bss` | `0x3000` | `0x12000` | `0x4` | `0x5` | R+W |

程序头的位置描述“到哪里读元数据”，`p_offset` 描述“到哪里读段内容”，两者不能混用。

第 3 号程序头的位置可用公式验证：

```text
0x40 + 3 × 0x38 = 0xE8
```

用下面的命令读取这 56 字节：

```bash
od -Ax -tx1 -j 232 -N 56 build/usr/print_a.elf
```

```text
0000e8 01 00 00 00 06 00 00 00 00 30 00 00 00 00 00 00
0000f8 00 20 01 00 00 00 00 00 00 20 01 00 00 00 00 00
000108 04 00 00 00 00 00 00 00 05 00 00 00 00 00 00 00
000118 00 10 00 00 00 00 00 00
```

解码得到 `p_type = 1`、`p_flags = 6`、`p_offset = 0x3000`、`p_vaddr = 0x12000`、`p_filesz = 4`、`p_memsz = 5`、`p_align = 0x1000`。

### 7.3 可写段的 5 个字节

文件偏移 `0x3000` 处是：

```text
文件偏移        0x3000  0x3001  0x3002  0x3003
文件中的字节       10      27      00      00
                   ↓       ↓       ↓       ↓     补零
用户内存中的字节   10      27      00      00      00
虚拟地址       0x12000 0x12001 0x12002 0x12003 0x12004
               └──────── remaining ──────────┘  marker
```

按小端序读出 `10 27 00 00`，得到 `0x2710 = 10000`。`marker` 位于段内偏移 4，超出文件支持的 `[0, 4)`，但仍在内存区间 `[0, 5)` 内，因此它的初值由补零产生。

### 7.4 从入口反查文件偏移

[用户链接脚本](../../usr/app.ld) 用 `ENTRY(user_main)` 指定入口。本次 `e_entry = 0x1014C`，落在第一个可执行段：

```text
段内偏移 = 0x1014C - 0x10000 = 0x14C
文件偏移 = 0x1000 + 0x14C    = 0x114C
```

因为 `0x14C < p_filesz = 0x1E6`，入口对应真实文件字节，能通过 UCore 的入口检查。用下面的命令核对：

```bash
od -Ax -tx1 -j 4428 -N 4 build/usr/print_a.elf
riscv64-unknown-elf-objdump -d --disassemble=user_main build/usr/print_a.elf
```

文件中的 `17 27 00 00` 对应：

```text
1014c: 00002717    auipc a4,0x2
10150: eb472703    lw    a4,-332(a4)  # 12000 <remaining>
```

第一条指令把当前地址加上 `0x2000`，第二条再从计算出的地址减去 332，最终访问 `0x12000` 的 `remaining`。

## 8. 节头和符号表：用于检查，不参与当前装载

### 8.1 ELF64 节头布局

节头表第 `i` 项位于 `e_shoff + i × e_shentsize`。ELF64 节头通常为 64 字节：

| 项内偏移 | 字段 | 字节数 | 含义 |
| --- | --- | ---: | --- |
| `+0x00` | `sh_name` | 4 | 节名在节名字符串表中的偏移 |
| `+0x04` | `sh_type` | 4 | `PROGBITS`、`NOBITS`、`SYMTAB` 等类型 |
| `+0x08` | `sh_flags` | 8 | 可写、分配、可执行等节属性 |
| `+0x10` | `sh_addr` | 8 | 若节参与装载，其虚拟地址 |
| `+0x18` | `sh_offset` | 8 | 节内容或记录位置的文件偏移 |
| `+0x20` | `sh_size` | 8 | 节大小 |
| `+0x28` | `sh_link` | 4 | 与类型相关的另一个节索引 |
| `+0x2C` | `sh_info` | 4 | 与类型相关的附加信息 |
| `+0x30` | `sh_addralign` | 8 | 节对齐 |
| `+0x38` | `sh_entsize` | 8 | 固定大小记录的项长，例如符号表项 |

`e_shstrndx` 指向 `.shstrtab`，各节的 `sh_name` 是这张字符串表内的偏移。通用节解析器还要检查字符串表的文件范围，并确保节名在表内遇到终止 NUL。

`SHT_NOBITS` 是装载时最容易误解的节类型：它不占文件内容，`sh_offset` 不能当作零初始化数据的来源。例如本次 `.bss` 的 `sh_offset = 0x3004`、`sh_size = 1`，这表示内存中 `0x12004` 的一字节零，不表示应从文件的 `0x3004` 读取初值。

### 8.2 用符号核对入口和变量

在 `readelf -sW` 中找到符号，再按 `Ndx` 查 `readelf -SW` 中同编号的节。本次构建的关键符号为：

| 符号 | 用户虚拟地址 | 大小 | 节与类型 | 含义 |
| --- | ---: | ---: | --- | --- |
| `user_main` | `0x1014C` | 154 | `.text` · `PROGBITS` | 用户程序入口函数 |
| `symbol` | `0x11000` | 2 | `.rodata` · `PROGBITS` | 字符串 `"A"`，字节为 `41 00` |
| `remaining` | `0x12000` | 4 | `.data` · `PROGBITS` | 初值 10000 |
| `marker` | `0x12004` | 1 | `.bss` · `NOBITS` | 初值为零 |

`.symtab` 保存符号记录，`.strtab` 保存符号名，`.shstrtab` 保存节名，`.debug_*` 保存调试信息。当前装载器不需要解析这些节，因为程序头已经给出完整的运行时内存布局。若以后实现调试器、动态链接或符号化栈回溯，再增加节头和符号表解析。

## 9. 通用解析器还要处理的边界

当前项目输入由自己的链接脚本生成，所以 `user_app_parse()` 只实现所需子集。编写通用 ELF 工具时，还应考虑：

- **扩展编号**：`e_phnum == PN_XNUM (0xffff)` 时，真实程序头数在节头 0 的 `sh_info`；`e_shnum == 0 && e_shoff != 0` 时，真实节数在节头 0 的 `sh_size`；`e_shstrndx == SHN_XINDEX (0xffff)` 时，真实索引在节头 0 的 `sh_link`。当前 UCore 装载器没有实现这套逻辑。
- **大端和其他位宽**：先按 `EI_DATA` 解码字段，再按 `EI_CLASS` 选择 ELF32 或 ELF64 布局。
- **节和字符串表**：检查 `e_shoff`、节头项长、节数、节内容范围、字符串偏移和终止 NUL。
- **动态程序**：`ET_DYN`、`PT_INTERP`、`PT_DYNAMIC`、重定位和加载基址需要额外语义，不能仅靠复制 `PT_LOAD` 完成。
- **资源上限**：即使表范围检查安全，也应限制项数、段数和后续内存分配，防止畸形文件消耗过多资源。
- **处理器 ABI**：除 `e_machine` 外，按目标 psABI 检查 `e_flags`、指令集和调用约定。

这些通用能力不应替代 UCore 自己的地址窗口、段重叠、权限和入口检查。

## 10. 测试解析器

[`tests/user_apps.c`](../../tests/user_apps.c) 已用真实文件和修改过的副本覆盖关键路径。实现同类解析器时，至少应验证：

| 用例 | 预期 |
| --- | --- |
| 当前 `print_a`、`print_b` | 成功，得到 3 个段和正确入口、权限、文件范围 |
| 文件短于 ELF 头，或段文件内容被截断 | 失败 |
| `e_phoff = UINT64_MAX` | 失败且不能溢出或越界读取 |
| 入口在可执行段的文件内容末尾、可写段或 BSS 中 | 失败 |
| 给 R+X 段增加 W 权限 | 失败 |
| `p_filesz > p_memsz` | 失败 |
| 段超出用户映像窗口或 `p_memsz = UINT64_MAX` | 失败 |
| `p_align = 3`，或虚拟地址与文件偏移不同余 | 失败 |
| 两个装载段占同一页 | 失败 |
| 最后一个程序头损坏 | 失败，并保持调用者原输出不变 |
| 只有一个 R+X 段 | 成功 |
| 文件大小为零、内存大小非零的可写段 | 成功并全部补零 |

从仓库根目录运行：

```bash
./tests/user_apps.sh
./tests/boot.sh
./tests/user_faults.sh
```

`tests/user_apps.sh` 在宿主机上直接测试解析器，并使用系统 `<elf.h>` 独立核对结果；`boot.sh` 验证两个 ELF 实际装载、调度和退出；`user_faults.sh` 验证只读段和栈保护页的映射行为。

## 参考资料

- [ELF gABI：文件头](https://gabi.xinuos.com/elf/02-eheader.html)
- [ELF gABI：节头与节](https://gabi.xinuos.com/elf/03-sheader.html)
- [ELF gABI：程序头与段](https://gabi.xinuos.com/elf/07-pheader.html)
- [RISC-V psABI：ELF 目标文件](https://riscv-non-isa.github.io/riscv-elf-psabi-doc/#elf-object-files)
- [UCore ELF 类型和常量](../../third_party/musl/elf.h)
- [UCore 解析器](../../src/user_apps.c) · [段输出结构](../../src/user_apps.h) · [逐页装载](../../src/address_space.c) · [解析器测试](../../tests/user_apps.c)
- [独立用户态 ELF 的构建与装载](08-user-app-elf-loading.md)
