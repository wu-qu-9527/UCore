# RISC-V 中断、Trap 与定时器

本文介绍 RV64 的 M、S、U 模式下，CPU 如何接收中断、处理异常并恢复执行。UCore 的 S 模式定时器是贯穿全文的例子。想跟着代码学，可以先跑末尾的 QEMU 跟踪命令，再对照 `timer_wait_until()` 和 `supervisor_trap()` 阅读。 [定时器源码](../../src/arch/riscv/timer.c) · [Trap 入口](../../src/arch/riscv/trap.c)

## Trap、中断与异常

**Trap（陷阱）**指 CPU 转入处理函数这一过程。触发它的事件有两种。

| 类型 | 何时发生 | 例子 |
| --- | --- | --- |
| 异步中断（interrupt） | 某个中断源请求 CPU 处理事件 | 定时器到期、软件中断、外部设备中断 |
| 同步异常（exception） | 当前指令的执行触发事件 | `ecall` 请求系统服务、非法指令、断点、页故障 |

RV64 的 `scause` 和 `mcause` 用最高位区分这两类事件。位 63 为 `1` 表示中断，为 `0` 表示同步异常，低位保存原因编号。因此原因编号要和最高位一起读。例如 `0x8000000000000005` 是 S 模式定时器中断，`0x5` 则是读内存访问故障。 [RISC-V S 模式原因编号表](https://docs.riscv.org/reference/isa/v20240411/_attachments/riscv-privileged.pdf#page=102)

| 原因编号 | 异步中断（位 63 为 `1`） | 同步异常（位 63 为 `0`） |
| --- | --- | --- |
| `1` | S 模式软件中断 | 取指访问故障 |
| `2` | — | 非法指令 |
| `3` | M 模式软件中断 | 断点 |
| `5` | S 模式定时器中断 | 读内存访问故障 |
| `7` | M 模式定时器中断 | 写内存或原子操作访问故障 |
| `8` | — | 来自 U 模式的 `ecall` |
| `9` | S 模式外部中断 | 来自 S 模式的 `ecall` |
| `11` | M 模式外部中断 | 来自 M 模式的 `ecall` |
| `12`、`13`、`15` | — | 分别为取指、读、写或原子操作页故障 |

## 谁来处理 Trap

RISC-V 默认由 M 模式处理 trap。M 模式固件可以通过 `mideleg` 委托异步中断，通过 `medeleg` 委托同步异常。每个寄存器的第 `n` 位对应相应类型的原因编号 `n`。委托允许来自 S 或 U 模式的事件直接进入 S 模式。发生在 M 模式的同步异常仍由 M 模式处理。 [RISC-V M 模式委托寄存器](https://docs.riscv.org/reference/isa/priv/machine.html)

UCore 的两条路径可以在同一份 QEMU 跟踪里看到：

- **定时器到期**。`mideleg[5]` 将 S 模式定时器中断委托给 S 模式，CPU 从向量表的第 5 项跳到 `supervisor_trap`。
- **内核请求 SBI 服务**。UCore 在 S 模式执行 `ecall`，产生原因编号 `9` 的同步异常。在当前启动配置下，该异常交给 M 模式的 OpenSBI，用于串口输出、设置定时器和关机。 [OpenSBI 与 UCore 的调用](02-opensbi-kernel.md)

## 寄存器速查

| 寄存器或字段 | 含义 | 在 UCore 中怎样用 |
| --- | --- | --- |
| `time` | 按平台频率递增的计数器 | 用 `rdtime` 读当前值，将 `当前值 + 间隔` 作为绝对触发时间传给 `sbi_set_timer()`。 |
| `sip.STIP`（位 5） | S 模式定时器中断已挂起 | 触发时间到达后置位。调试时用它确认定时器是否已经到期。SBI 设置未来的触发时间时会清除这次挂起状态。 |
| `sie.STIE`（位 5） | 允许 S 模式定时器这一中断源 | 设置首次触发时间后置位，收到最后一次中断或重新设置定时器失败时清零。 |
| `sstatus.SIE`（位 1） | CPU 在 S 模式执行时的全局中断开关 | 配置期间保持清零。`wfi` 唤醒后短暂置位，让挂起的定时器中断进入处理函数。 |
| `stvec` | S 模式陷阱入口，高位存基址，低两位指定模式 | 使用按 256 字节对齐的 `supervisor_trap_vector` 作为基址，模式设为 `1`（Vectored）。 |
| `scause` | 触发陷阱的原因。RV64 的位 63 表示中断，低位存原因编号 | 处理函数匹配 `0x8000000000000005`，其中原因编号 `5` 表示 S 模式定时器中断。 |
| `sepc` | 进入陷阱时保存的指令地址 | 异常日志用它定位现场。定时器处理完成后，`sret` 从 `sepc` 指向的位置恢复执行。 |
| `stval` | 与异常有关的附加值 | 调试页故障时，非零值可给出出错的虚拟地址。需要结合 `scause` 解读，具体事件也可能给出零。 |
| `sscratch` | 留给 S 模式软件的临时寄存器 | 常用于保存每个 hart 的内核上下文指针，以便从 U 模式进入 trap 时找到内核栈。当前定时器处理函数沿用启动时设置的栈。 |
| `sstatus.SPIE`（位 5）、`SPP`（位 8） | 进入陷阱前的 `SIE` 值和特权级 | 硬件在进入陷阱时保存这些状态并清除 `SIE`，`sret` 用它们恢复中断状态和特权级。 |

M 模式有对应的一组寄存器。`mtvec` 指定入口，`mcause`、`mepc`、`mtval` 记录原因和现场，`mscratch` 留给固件使用。`mip` 和 `mie` 分别记录中断挂起状态和单个中断源的使能状态。`mstatus.MIE`、`MPIE`、`MPP` 分别记录 M 模式全局中断使能、保存的使能状态和 trap 前的特权级，返回指令是 `mret`。 [RISC-V M 模式寄存器规范](https://docs.riscv.org/reference/isa/priv/machine.html) · [RISC-V S 模式寄存器规范](https://docs.riscv.org/reference/isa/priv/supervisor.html)

## 中断如何交付

对当前在 S 模式运行的 UCore，一个已经委托给 S 模式的定时器中断需要满足三个条件：

1. `sip.STIP = 1`，定时器已经到期并挂起。
2. `sie.STIE = 1`，这个中断源已使能。
3. `sstatus.SIE = 1`，S 模式允许交付异步中断。

如果 CPU 当时在 U 模式，已使能且挂起的 S 模式中断可以进入 S 模式，`sstatus.SIE` 不参与此时的判断。同步异常按事件和委托规则处理。 [RISC-V S 模式中断条件](https://docs.riscv.org/reference/isa/priv/supervisor.html)

**处理函数还要处理设备的中断源。** 对 UCore 的定时器，`sbi_set_timer()` 设置一个未来的绝对时间，同时清除当前挂起状态。关掉 `STIE` 会阻止交付，定时器是否仍然挂起可以看 `STIP`。外部设备的中断则按设备和中断控制器的规则确认或清除。 [SBI TIME 规范](https://github.com/riscv-non-isa/riscv-sbi-doc/blob/master/src/ext-time.adoc)

支持 `Sstc` 扩展的平台提供 S 模式比较寄存器 `stimecmp`，当 `time >= stimecmp` 时定时器中断挂起。UCore 通过 SBI `TIME` 接口请求 OpenSBI 配置定时器，内核代码使用同一套逻辑。 [RISC-V `stimecmp` 规范](https://docs.riscv.org/reference/isa/priv/supervisor.html)

## CPU 进入和退出 Trap 时做了什么

1. **保存硬件现场。** 以进入 S 模式为例，CPU 写入 `sepc`、`scause` 和 `stval`，把原特权级写入 `SPP`，把 `SIE` 复制到 `SPIE`，随后清除 `SIE`。这样处理函数能先保存自己需要的上下文。
2. **跳到入口。** `stvec.MODE = 0` 是 Direct，所有 S 模式 trap 都到 `BASE`。UCore 使用 Vectored（`MODE = 1`），同步异常进入 `BASE`，异步中断进入 `BASE + 4 × 原因编号`。例如定时器中断进入 `BASE + 0x14`。每个表项用一条 4 字节的跳转指令进入 `supervisor_trap`。 [RISC-V `stvec` 规范](https://docs.riscv.org/reference/isa/priv/supervisor.html)
3. **由软件保存通用寄存器。** UCore 在运行用户程序时把内核栈指针保存在 `sscratch`。收到 U 模式 trap 后，汇编入口先切换到内核栈，再保存寄存器。S 模式的 trap 沿用当时的内核栈。 [UCore trap 汇编入口](../../src/arch/riscv/trap.S)
4. **恢复执行。** `sret` 将 `PC` 设为 `sepc`，通过 `SPP` 恢复特权级，通过 `SPIE` 恢复 `SIE`。定时器处理保持 `sepc`，继续原来的执行流。如果页故障处理成功，也可以保留 `sepc` 来重试那条指令。 [RISC-V trap 返回指令](https://docs.riscv.org/reference/isa/v20250508/_attachments/riscv-privileged.pdf#page=65)

`ecall` 触发时，硬件保存的是这条指令自身的地址。`ecall` 的编码宽度是 4 字节。UCore 处理用户程序的输出调用后，将保存的 `sepc` 加 4，再用 `sret` 回到 U 模式的下一条指令。程序退出时，汇编入口恢复进入 U 模式前保存的内核现场，从 `user_run()` 返回。SBI 调用则由固件将 `mepc` 加 4，再通过 `mret` 返回。 [UCore trap 处理](../../src/arch/riscv/trap.c) · [RISC-V `ecall` 规范](https://docs.riscv.org/reference/isa/v20250508/_attachments/riscv-privileged.pdf#page=65)

## 对照 `timer_wait_until()` 阅读

1. 内核在启用 Sv39 前调用 `trap_init()`，把向量表地址与模式位写入 `stvec`。`timer_wait_until()` 通过 `csrrc` 保存 `sstatus` 并清除 `SIE`，再记录截止时间并清除 `wait_expired` 标志。
2. `start_timer()` 把最早的睡眠截止时间传给 `sbi_set_timer()`，随后打开 `sie.STIE`。当前 QEMU `virt` 的频率是 10 MHz，所以间隔 `10000000` 对应约 1 秒。
3. 主循环在 `SIE = 0` 时检查到期标志并执行 `wfi`。挂起的定时器仍能唤醒 `wfi`。随后设置 `SIE` 交付中断，处理返回后立即清除 `SIE`，再检查到期标志。这样即使定时器在检查到期标志和执行 `wfi` 之间到期，它也会保持挂起，唤醒等待。 [RISC-V `wfi` 规范](https://docs.riscv.org/reference/isa/v20250508/_attachments/riscv-privileged.pdf#page=66)
4. 汇编入口 `supervisor_trap` 保存寄存器，随后由 `trap_handle()` 读取 `scause` 并将定时器中断交给 `timer_handle_interrupt()`。处理函数确认到期后关闭 `STIE` 并设置 `wait_expired`。`timer_wait_until()` 随后用 `UINT64_MAX` 清除挂起状态并恢复调用前的 `SIE`。

## 在本机验证和排查

默认内核完成初始化后打印 `Shutdown.`。在 Linux 上运行以下命令检查启动流程，再使用睡眠测试观察定时器抢占。

```bash
. ./env.sh
./build.sh
./run.sh --kernel
./tests/boot.sh
./tests/user_sleep.sh
```

在 Windows 上从仓库根目录运行对应的 PowerShell 命令。

```powershell
. .\env.ps1
.\build.ps1
.\run.ps1
.\tests\boot.ps1
```

要对照异步中断和同步异常，开启 QEMU 中断跟踪，再查看陷阱处理函数的反汇编。Linux 示例采用 `-icount shift=5,sleep=off`，以虚拟指令时间稳定触发抢占。

```bash
"${QEMU:-qemu-system-riscv64}" -machine virt -bios "$UCORE_BIOS" -smp 1 -nographic -kernel build/tests/sleep.elf -icount shift=5,sleep=off -d int -D build/timer-trace.log
grep -E 'desc=(s_timer|user_ecall|supervisor_ecall)' build/timer-trace.log
riscv64-unknown-elf-objdump -d --disassemble=supervisor_trap_vector build/kernel.elf
riscv64-unknown-elf-objdump -d --disassemble=supervisor_trap build/kernel.elf
```

```powershell
qemu-system-riscv64.exe -machine virt -bios default -smp 1 -nographic -kernel .\build\kernel.elf -d int -D .\build\timer-trace.log
Select-String -LiteralPath .\build\timer-trace.log -Pattern 'desc=(s_timer|user_ecall|supervisor_ecall)'
riscv64-unknown-elf-objdump.exe -d --disassemble=supervisor_trap_vector .\build\kernel.elf
riscv64-unknown-elf-objdump.exe -d --disassemble=supervisor_trap .\build\kernel.elf
```

当前 App 由 10 ms 时间片轮转调度。`desc=s_timer` 对应一次定时器触发，行中显示 `async:1` 和 `cause:0000000000000005`，对应的 RV64 `scause` 为 `0x8000000000000005`。用户程序执行 `ecall` 时会出现 `desc=user_ecall`，它的 `async` 为 `0`，原因编号为 `8`。内核发起 SBI 调用时会出现 `desc=supervisor_ecall`，原因编号为 `9`。反汇编中的 `sret` 用于从定时器中断或可返回的系统调用恢复执行。 [特权级切换流程](07-riscv-privilege-switch.md) · [QEMU RISC-V 跟踪事件名称](https://github.com/qemu/qemu/blob/master/target/riscv/cpu.c)

要查 trap 发生时内核执行到了哪里，取跟踪中 `epc` 或内核日志中 `sepc` 的地址，去掉 `0x` 前缀，在 `riscv64-unknown-elf-objdump -d build/kernel.elf` 的完整反汇编里查找该地址。Windows 对应的命令是 `riscv64-unknown-elf-objdump.exe -d .\build\kernel.elf`。

| 现象 | 从哪里查 |
| --- | --- |
| 一次定时器中断也没有 | 检查 `sbi_set_timer()` 的返回状态，以及触发时间是否等于 `time + interval`。若 `STIP` 已置位，继续检查 `STIE`、`SIE`、`stvec` 和委托设置。 |
| 只有第一次中断 | 检查 `supervisor_trap()` 是否为下一次中断重新设置了未来的触发时间，以及 SBI 是否返回成功。 |
| 同一中断反复进入 | 检查中断源的挂起状态是否已经清除。对定时器，确认新的绝对触发时间晚于当前 `time`。 |
| 出现意外陷阱日志 | 读 `scause` 的最高位和原因编号区分类型，再用 `sepc` 定位相关指令。调试访问故障或页故障时，可结合 `stval` 检查访问地址。 |

了解 SBI 的参数寄存器和 OpenSBI 如何进入 S 模式，可继续阅读 [OpenSBI 与 UCore 的调用](02-opensbi-kernel.md)。
