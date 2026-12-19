# RISC-V 特权级切换

UCore 启动时先由 M 态的 OpenSBI 把控制权交给 S 态内核。内核启用 Sv39 后，轮流执行两个 U 态 App。第一个打印 10000 次 `A`，第二个打印 10000 次 `B`。定时器按 10 ms 时间片触发轮转。两个 App 退出后，内核请求关机。 [内核启动代码](../../src/kernel.c) · [用户程序](../../usr/print_a.c)

```mermaid
sequenceDiagram
    participant A as U 态 print_a
    participant S as S 态任务管理器
    participant B as U 态 print_b
    Note over S: 装载两个 ELF 并建立各自的页表
    S->>A: 设置 10 ms 时间片，激活 A 的页表并首次 sret
    loop 两个任务均就绪时轮转
        A->>S: 时间片到期，触发定时器中断
        Note over S: 保存 A 的用户寄存器和内核上下文
        S->>B: 设置新时间片，激活 B 的页表并运行 B
        B->>S: 时间片到期，触发定时器中断
        S->>A: 设置新时间片，激活 A 的页表并恢复 A
    end
    Note over S: 两个 App 都退出后，内核请求关机
```

## OpenSBI 从 M 态交接到 S 态

OpenSBI 将 `mstatus.MPP` 设为 S 态，将 `mepc` 设为内核入口 `_start` 的地址 `0x80200000`，然后执行 `mret`。CPU 根据这两个 CSR 切到 S 态并从 `_start` 取指。此时 `a0` 传入 hart ID，`a1` 传入设备树地址。`_start` 设置内核栈，再调用 `kernel_main()`。 [OpenSBI 的模式切换](https://github.com/riscv-software-src/opensbi/blob/v1.8.1/lib/sbi/sbi_hart.c#L714-L777) · [UCore 启动汇编](../../src/arch/riscv/boot.S) · [OpenSBI 启动与 SBI 调用](02-opensbi-kernel.md)

内核通过 `trap_init()` 将 `sscratch` 清零，将 256 字节对齐的向量表地址与 Vectored 模式位写入 `stvec`，再建立并启用内核的 Sv39 页表。每个 App 的根页表从虚拟地址 `0x10000` 起分别映射代码（`R+X+U`）、常量（`R+U`）和可写数据（`R+W+U`）。栈页从 `0x3ffff000` 起映射为 `R+W+U`。各页表共享 `U` 位为零的内核映射，供 S 态访问代码和栈的后备内存，也保证用户态进入 trap 时可以直接执行内核代码并切换到内核栈。 [Trap 初始化](../../src/arch/riscv/trap.c) · [Sv39 页表实现](../../src/arch/riscv/sv39.c) · [用户区域布局](../../src/user_layout.h)

## 内核从 S 态进入 U 态

SCons 将 `usr/` 中的两个 App 分别链接为 `build/usr/print_a.elf` 和 `build/usr/print_b.elf`，入口均为各自的 `user_main`。内核镜像内嵌这两份 ELF，每个示例 ELF 含三个 `PT_LOAD` 段。每个任务有独立的全局变量和用户栈。 [App 链接脚本](../../usr/app.ld) · [ELF 装载代码](../../src/user_apps.c)

启用 Sv39 后，任务管理器先调用 [`user_app_parse()`](../../src/user_apps.c) 校验 ELF，再将解析结果交给 [`address_space_init()`](../../src/address_space.c) 建立独立页表、分配一页用户栈并装入代码。装载完成后，任务管理器执行 `fence.i` 同步指令读取。首次分派时，内核激活任务的页表，将 ELF 头中的 `e_entry` 和当前 App 的栈顶传给 `user_run()`。汇编入口依次做以下准备。

1. 在内核栈上保存调用现场，包括返回地址 `ra`、调用时的栈指针和原来的 `sstatus`。用户程序退出时使用这份现场回到 `task_start()`。
2. 清除 `sstatus.SPP`，将 `sepc` 指向调用者传入的 App 入口。`sret` 用 `SPP` 决定返回的特权级，用 `sepc` 决定下一条指令的地址。这里设置的目标是 U 态入口。代码同时清除 `SPIE`、`SIE` 和 `SUM`，其中 `SUM=0` 使 S 态对用户页的读写受到限制。
3. 将保存内核现场的栈指针写入 `sscratch`，再把 `sp` 改成调用者传入的用户栈顶。清空其余通用寄存器后执行 `sret`，用户程序开始运行。 [UCore `user_run`](../../src/arch/riscv/trap.S) · [RISC-V `sstatus` 与 `sscratch`](https://docs.riscv.org/reference/isa/v20260120/priv/supervisor.html)

## 用户 `ecall` 进入 S 态，换栈并保存现场

这两个 App 调用 `user_putchar()` 和 `user_exit()`。这些函数将各自的调用编号和参数交给汇编入口 `user_syscall()`。入口把编号放进 `a7`，把两个参数依次放进 `a0` 和 `a1`（未用参数传 0），然后执行 `ecall`。 [用户接口实现](../../usr/syscall.c) · [共享调用编号](../../src/syscall_ids.h) · [RISC-V `ecall` 入口](../../usr/user_ecall.S)

OpenSBI 配置的 `medeleg` 将 U 态 `ecall` 委托给 S 态。硬件把原因 `8` 写入 `scause`，把 `ecall` 自身的地址保存到 `sepc`，将来源特权级记入 `SPP`，把 `SIE` 保存到 `SPIE` 再清除 `SIE`。同步异常从向量表的第 0 项跳到 `supervisor_trap`，此时 `sp` 仍保存着用户栈指针。 [OpenSBI 异常委托](https://github.com/riscv-software-src/opensbi/blob/v1.8.1/lib/sbi/sbi_hart.c#L195-L230) · [RISC-V S 态 trap 规范](https://docs.riscv.org/reference/isa/v20260120/priv/supervisor.html)

汇编入口先交换 `sp` 和 `sscratch`。`bnez` 检查交换后的 `sp`，也就是进入 trap 之前 `sscratch` 的值。

```asm
csrrw sp, sscratch, sp
bnez  sp, .Ltrap_from_user
csrrw sp, sscratch, sp
```

| trap 来源 | 交换前的 `sscratch` | 第一次交换后的 `sp` / `sscratch` | `bnez` 的结果 |
| --- | --- | --- | --- |
| U 态，例如用户 `ecall` | 内核栈指针 | 内核栈指针 / 用户栈指针 | 跳到 `.Ltrap_from_user`，此时已经可以使用内核栈。 |
| S 态，例如定时器打断内核 | `0` | `0` / 原来的内核栈指针 | 继续执行第二条 `csrrw`，取回内核栈指针并清零 `sscratch`。 |

两条路径都在内核栈上预留一个 trap frame，先保存原来的 `t0`，再用它暂存被打断时的 `sp`。U 态路径用 `csrrw t0, sscratch, zero` 取回用户栈指针，同时将 `sscratch` 清零。S 态路径则将当前 `sp` 加上帧大小，算出预留空间前的栈指针。随后两条路径汇合到 `.Lsave_trap`。 [UCore trap 汇编](../../src/arch/riscv/trap.S)

1. `sd t0, TRAP_SP_OFFSET(sp)` 把被打断时的 `sp` 写入 `frame->sp`。`transfer_registers sd` 展开为一组 `sd`，保存 `ra`、`a0`、`a7` 等剩余通用寄存器。
2. 汇编读取 `sepc` 和 `sstatus`，并写到同一份 trap frame。如果来自 U 态，接着从 `user_run()` 保存的内核现场取回内核的 `gp` 和 `tp`。
3. `mv a0, sp` 把 trap frame 的地址作为参数传给 C 函数 `trap_handle()`。此时硬件寄存器 `a0` 用于传递指针，用户原来的参数已经保存在 `frame->a0`。 [帧布局](../../src/arch/riscv/trap_frame.h) · [C 处理函数](../../src/arch/riscv/trap.c)

以前使用 GCC 的 `interrupt("supervisor")` 属性时，编译器用进入函数时的 `sp` 压栈。U 态 trap 若直接走这个入口，保存寄存器的指令会在 `SUM=0` 时尝试写入用户页并触发页故障。现在向量表的跳转指令进入 `supervisor_trap`，由汇编切换栈并保存和恢复现场，由 C 函数 `trap_handle()` 分发。 [UCore 汇编入口](../../src/arch/riscv/trap.S) · [GCC 中断函数属性](https://gcc.gnu.org/onlinedocs/gcc/RISC-V-Attributes.html) · [GNU 汇编器 RISC-V 对齐指令](https://sourceware.org/binutils/docs/as/RISC_002dV_002dDirectives.html)

## 内核请求 M 态输出字符，再回到 U 态

1. `trap_handle()` 根据 `scause=8` 和保存的 `SPP=0` 识别用户系统调用，并把 trap frame 里的 `sepc` 加 4。这样返回时会接着执行用户 `ecall` 后的指令。
2. `USER_SYS_CONSOLE_PUTCHAR` 取出保存的 `a0` 作为字符，调用 `sbi_console_write_byte()`。内核这次用 `a7` 指定 SBI Debug Console 扩展、`a6` 指定写单字节功能，执行另一条 `ecall`。这条 S 态 `ecall` 进入 M 态 OpenSBI。固件输出字符，再用 `mret` 回到内核 `ecall` 的下一条指令。
3. `trap_handle()` 将用户返回值写入 `frame->a0`。汇编回写保存的 `sepc` 和 `sstatus`，把内核栈指针重新放入 `sscratch`。随后用 `transfer_registers ld` 恢复通用寄存器，最后恢复 `t0` 和用户 `sp`，执行 `sret` 回到 U 态。 [系统调用分发](../../src/arch/riscv/trap.c) · [SBI 调用实现](../../src/arch/riscv/sbi.c) · [Trap 返回路径](../../src/arch/riscv/trap.S)

## 时间片到期后切换任务

调度器在每次分派时把 SBI 定时器设为 10 ms 时间片终点和最早睡眠截止时间中的较早者。来自 U 态的定时器中断把用户寄存器和 `sepc` 保存到当前任务的内核栈。随后 `task_yield()` 将任务标为就绪并切回管理器。中断保留原来的 `sepc`，任务恢复时从被打断的位置继续。

管理器恢复内核的根页表，按轮转顺序选中下一个就绪任务，并在切换上下文前激活该任务的根页表。任务首次运行时进入 `user_main`。已运行过的任务从上次挂起的 `task_switch()` 返回，沿原来的 trap 返回路径恢复用户寄存器，再执行 `sret`。 [任务管理器](../../src/task.c) · [系统调用分发](../../src/arch/riscv/trap.c)

## 用户程序退出后回到 `task_start()`

每个 App 完成 10000 次打印后，通过 `USER_SYS_EXIT` 以状态 `0` 退出。`trap_handle()` 返回 `true`，汇编跳到 `.Luser_exit`。它取出退出状态，释放本次 trap 保存的用户现场，再恢复 `user_run()` 进入 U 态前保存的内核寄存器、内核栈和 `sstatus`。此时 CPU 已在 S 态，普通的 `ret` 使用恢复后的 `ra` 回到 `task_start()`。任务记录退出状态后切回任务管理器，由管理器继续调度就绪任务。任务管理器运行完两个 App 后返回，内核调用 OpenSBI 关机。 [用户程序](../../usr/print_a.c) · [退出路径](../../src/arch/riscv/trap.S) · [内核启动流程](../../src/kernel.c)

如果 U 态程序触发页故障或非法指令等同步异常，内核记录 `scause`、`sepc` 和 `stval`，通过同一条退出路径返回状态 `-1`。调度器随后继续运行其他就绪任务。S 态异常会记录诊断信息并请求关机。 [异常处理](../../src/arch/riscv/trap.c)

## 在 QEMU 中验证

在 Linux 上从仓库根目录运行以下命令。

```bash
. ./env.sh
./build.sh
./tests/boot.sh
./run.sh -icount shift=8 -d int -D build/privilege-trace.log
grep -E 'desc=(user_ecall|supervisor_ecall|s_timer)' build/privilege-trace.log
```

| 跟踪事件 | 当前启动中的含义 |
| --- | --- |
| `user_ecall`，`async:0`，原因编号 `8` | U 态 App 输出字符，并发起退出调用。 |
| `supervisor_ecall`，`async:0`，原因编号 `9` | S 态内核调用 OpenSBI，例如串口输出、设置定时器和关机。 |
| `s_timer`，`async:1`，原因编号 `5` | 10 ms 时间片到期触发任务切换。 |

串口应先显示 `Sv39 enabled` 和两个 ELF 的装载消息，随后分批输出 10000 个 `A` 和 10000 个 `B`。每批数量随执行速度变化，两个 App 成功退出后打印 `Shutdown.`。冒烟测试校验装载次数、抢占恢复和退出状态。 [启动冒烟测试](../../tests/boot.sh) · [QEMU 跟踪事件名称](https://github.com/qemu/qemu/blob/master/target/riscv/cpu.c)
