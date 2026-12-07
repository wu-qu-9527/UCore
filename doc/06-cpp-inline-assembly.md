# C++ 内联汇编与 UCore 的 RV64 用法

内联汇编把汇编指令嵌入 C 或 C++ 函数。UCore 用它访问 RISC-V 控制和状态寄存器（CSR）、调用 OpenSBI、等待中断和同步页表切换。内核目前由 GCC 编译 C 源文件，下面介绍的 GNU 扩展汇编语法同样适用于 GCC 编译的 C++。C++ 标准把 `asm` 的支持和含义交给具体实现。UCore 的独立启动汇编则写在 `boot.S` 中。 [C++ 工作草案 `asm` 声明](https://eel.is/c++draft/dcl.asm) · [GCC 扩展汇编](https://gcc.gnu.org/onlinedocs/gcc/Extended-Asm.html) · [UCore 构建配置](../SConstruct) · [启动汇编](../src/arch/riscv/boot.S)

## 从一个 C++ 函数开始

```cpp
unsigned long rv64_add(unsigned long lhs, unsigned long rhs)
{
    unsigned long sum;
    asm("add %[sum], %[lhs], %[rhs]"
        : [sum] "=r"(sum)
        : [lhs] "r"(lhs), [rhs] "r"(rhs));
    return sum;
}
```

`add` 是 RV64 指令。GCC 先为 `lhs` 和 `rhs` 准备通用寄存器，再把模板中的 `%[lhs]` 和 `%[rhs]` 替换成实际寄存器名。`%[sum]` 指定结果寄存器，`"=r"(sum)` 把其中的值交给 C++ 变量 `sum`。这里的结果完全由输入决定，若调用处无需结果，GCC 可以省去这条指令。GCC 也接受 `__asm__` 作为 `asm` 的替代拼写。 [GCC 汇编模板与操作数](https://gcc.gnu.org/onlinedocs/gcc/Extended-Asm.html) · [GCC 备用关键字](https://gcc.gnu.org/onlinedocs/gcc/Alternate-Keywords.html)

## 读懂模板和操作数

```text
asm [volatile] ("汇编模板" : 输出操作数 : 输入操作数 : clobber 列表);
```

方括号里的 `volatile` 是可选限定词。冒号划分各组，逗号分隔组内的操作数，末尾的空组可省略。有输入而输出为空时，`::` 保留了空的输出组。模板里的 `%0`、`%1` 按声明顺序从零编号，先数输出，再数输入。读写操作数 `"+r"` 写在输出组，占一个模板编号。也可以用 `[name]` 声明操作数名，再在模板里用 `%[name]` 引用。`\n\t` 产生换行和缩进，相邻的字符串字面量会拼接成同一个模板。

| 写法 | 编译器看到的含义 |
| --- | --- |
| `"=r"(result)` | 只写输出。汇编把值写到通用寄存器，再由编译器交给 `result`。 |
| `"r"(expr)` | 只读输入。编译器把表达式的值放入通用寄存器。 |
| `"i"(constant)` | 立即数输入。操作数须能作为汇编期常量使用，具体指令还会限制可编码的范围。 |
| `"+r"(value)` | 读写操作数。进入汇编时寄存器中已有 `value`，返回时用寄存器的新值更新 `value`。 |
| `"memory"` | clobber 声明。GCC 要考虑汇编可能访问显式操作数之外的内存，并据此约束附近的内存访问优化。 |

GCC 根据操作数和 clobber 理解汇编对周围代码的影响。汇编会更新的输入应声明为读写操作数。多条指令共用一个模板时，GCC 通常假定输入先用完、输出后写入，因此两者可能分配到同一寄存器。如果某个输出在其他输入用完之前就被写入，可用 `"=&r"` 声明提前写入的输出，避免这种重叠。 [GCC 输出与输入约束](https://gcc.gnu.org/onlinedocs/gcc/Extended-Asm.html#Output-Operands)

## `volatile` 和 `"memory"`

- `asm volatile` 告诉 GCC 保留这段有副作用或读取外部状态的汇编。比如 `rdtime` 每次读取的计数器值可能不同，编译器需要在循环中保留每次读取。无输出的 `asm` 隐含 `volatile`。GCC 仍可根据操作数依赖和 clobber 调整周围代码的位置。希望编译器将一组指令相邻输出时，可以把它们写在同一个模板里。 [GCC `volatile` 和汇编模板](https://gcc.gnu.org/onlinedocs/gcc/Extended-Asm.html)
- `"memory"` 约束 GCC 对内存访问的重排和缓存，是编译器层面的读写屏障。CPU 如何排序访问由硬件规则及相应指令决定。UCore 的页表切换同时使用 `"memory"` 和 `sfence.vma`，分别约束编译器对内存访问的处理和本 hart 的地址翻译。 [GCC clobber](https://gcc.gnu.org/onlinedocs/gcc/Extended-Asm.html#Clobbers-and-Scratch-Registers) · [RISC-V `SFENCE.VMA`](https://docs.riscv.org/reference/isa/v20260120/priv/supervisor.html)

## UCore 源码中的用法

### Trap 入口与 CSR 读写

`supervisor_trap()` 先通过 `csrr %0, scause` 读取 trap 原因。出现非预期 trap 时，它进一步读取指令地址 `sepc` 和附加信息 `stval`。两个结果都在输出组中，所以 `%0` 对应 `pc`，`%1` 对应 `value`。 [UCore `trap.c`](../src/arch/riscv/trap.c)

```c
asm volatile("csrr %0, sepc\n\t"
             "csrr %1, stval\n"
             : "=r"(pc), "=r"(value));
```

`trap_init()` 用 `asm volatile("csrw stvec, %0\n" :: "r"(supervisor_trap) : "memory");` 写入入口地址。输出组为空，此时 `%0` 是唯一的输入，对应保存函数地址的寄存器。异常后若固件关机调用返回，处理器进入 `asm volatile("wfi\n");` 循环。这是基本汇编形式，只有指令字符串。 [GCC 基本汇编](https://gcc.gnu.org/onlinedocs/gcc/Basic-Asm.html) · [RISC-V S 模式 CSR](https://docs.riscv.org/reference/isa/v20260120/priv/supervisor.html)

### 定时器的寄存器输入和立即数输入

`read_time()` 使用 `asm volatile("rdtime %0\n" : "=r"(now));` 读取 RV64 的 `time` 计数器。`timer_run()` 用 `csrrc %0, sstatus, %1` 将原 `sstatus` 写到 `previous_status`，同时按 `%1` 中的掩码清除 `SIE`。`csrs sie, %0` 和 `csrc sie, %0` 分别用寄存器掩码置位和清除 `STIE`。退出时，`csrs sstatus, %0` 使用 `"r"(previous_status & SSTATUS_SIE)` 恢复进入函数时的 `SIE` 状态。 [UCore `timer.c`](../src/arch/riscv/timer.c) · [RISC-V 计数器](https://docs.riscv.org/reference/isa/v20260120/unpriv/counters.html)

```c
asm volatile("wfi\n\t"
             "csrsi sstatus, %0\n\t"
             "csrci sstatus, %0\n"
             :: "i"(SSTATUS_SIE) : "memory");
```

这里的 `SSTATUS_SIE` 是 `1 << 1`。`"i"` 将 `%0` 替换为立即数 `2`，适合 `csrsi` 和 `csrci` 的 5 位无符号立即数字段。循环从检查条件到 `wfi` 一直保持 `SIE` 清零。若已单独启用的定时器中断变为挂起，hart 可以从 `wfi` 恢复，随后 `csrsi` 打开 `SIE` 以接受中断，`csrci` 再关闭它，之后 C 代码重新检查计数和状态。 [RISC-V CSR 指令](https://docs.riscv.org/reference/isa/v20260120/unpriv/zicsr.html) · [RISC-V `WFI`](https://docs.riscv.org/reference/isa/_attachments/riscv-privileged.pdf#page=71) · [UCore RISC-V 中断寄存器](03-riscv-interrupt-registers.md)

### SBI 调用的固定寄存器

```c
register unsigned long a0 asm("a0") = arg0;
register unsigned long a1 asm("a1") = arg1;
register unsigned long a6 asm("a6") = function;
register unsigned long a7 asm("a7") = extension;

asm volatile("ecall\n" : "+r"(a0), "+r"(a1) : "r"(a6), "r"(a7) : "memory");
```

`register ... asm("a0")` 是 GCC 的局部寄存器变量语法。变量作为内联汇编操作数时，这个声明将它绑定到 SBI 指定的寄存器。`ecall` 的指令文本没有 `%0` 等占位符，寄存器约定由 SBI 定义，仍需用操作数告诉 GCC 哪些寄存器会被读取和更新。 [GCC 局部寄存器变量](https://gcc.gnu.org/onlinedocs/gcc/Local-Register-Variables.html) · [UCore `sbi.c`](../src/arch/riscv/sbi.c)

进入 OpenSBI 时，`a7` 是扩展编号，`a6` 是功能编号，`a0` 和 `a1` 是 UCore 这个封装传入的两个参数。返回后 `a0` 是错误码，`a1` 是返回值，所以两者用 `"+r"` 声明为读写。当前封装返回 `(long)a0`，用途是报告调用状态。 [SBI 二进制调用约定](https://github.com/riscv-non-isa/riscv-sbi-doc/blob/master/src/binary-encoding.adoc) · [UCore OpenSBI 启动与调用](02-opensbi-kernel.md)

### Sv39 切换与 `satp` 回读

```c
asm volatile("sfence.vma x0, x0\n\t"
             "csrw satp, %1\n\t"
             "sfence.vma x0, x0\n\t"
             "csrr %0, satp\n"
             : "=r"(active_satp) : "r"(satp) : "memory");
```

`"r"(satp)` 是 `%1`，提供待写入的地址翻译配置。`"=r"(active_satp)` 是 `%0`，接收最后一条指令回读的值。C 代码随后比较两者，确认配置生效。第一条 `sfence.vma` 确保此前已对本 hart 可见的页表写入先于后续页表遍历，第二条在切换后使旧的地址翻译缓存项失效。两个 `x0` 将作用范围指定为所有虚拟地址和地址空间标识符（ASID）。 [UCore `sv39.c`](../src/arch/riscv/sv39.c) · [RISC-V 地址翻译屏障](https://docs.riscv.org/reference/isa/v20260120/priv/supervisor.html) · [UCore Sv39 内存管理](04-sv39-memory-management.md)

## 在生成的 ELF 中查看指令

在仓库根目录构建，然后反汇编 `build/kernel.elf`。`-M no-aliases` 展开指令别名，例如 `csrr` 会显示为使用 `zero` 源寄存器的 `csrrs`。反汇编中的 `a0`、`a5` 等是编译器最终分配的寄存器，可用于对照源码中的 `%0` 和 `%1`。

```bash
. ./env.sh
./build.sh
riscv64-unknown-elf-objdump -d -M no-aliases build/kernel.elf \
    | grep -E 'ecall|wfi|sfence\.vma|csrr(w|s|c)i?'
```

```powershell
. .\env.ps1
.\build.ps1
riscv64-unknown-elf-objdump.exe -d -M no-aliases .\build\kernel.elf |
    Select-String 'ecall|wfi|sfence\.vma|csrr(w|s|c)i?'
```

例如，一次构建中的 `csrrc a5, sstatus, a5` 将定时器代码的 `%0` 和 `%1` 都分配给了 `a5`。这条指令先读取 `a5` 中的清零掩码，再将原 `sstatus` 写回 `a5`，正好展示了 `"=r"` 输出与 `"r"` 输入可以共用寄存器的情形。
