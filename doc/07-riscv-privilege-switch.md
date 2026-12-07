# RISC-V 特权级切换

UCore 启动时先由 M 态的 OpenSBI 把控制权交给 S 态内核。内核启用 Sv39 后，依次进入 U 态执行三个 App。第一个打印 `Hello world` 并退出，第二个睡眠一秒并退出，第三个通过系统调用请求关机。 [内核启动代码](../src/kernel.c) · [用户程序](../usr/hello.c)

```mermaid
sequenceDiagram
    participant M as M 态 OpenSBI
    participant S as S 态 UCore
    participant U as U 态用户程序
    M->>S: mret 进入 _start
    Note right of S: user_run 保存内核调用现场
    S->>U: user_run 执行 sret
    loop 问候语的每个字符
        U->>S: ecall 请求输出
        Note right of S: 切到内核栈，保存用户现场
        S->>M: ecall 调用 SBI 控制台
        M-->>S: mret 返回内核
        Note right of S: 恢复用户寄存器、sepc 和 sp
        S-->>U: sret 恢复用户程序
    end
    U->>S: ecall 退出 hello App
    S->>U: sret 启动 sleep App
    U->>S: ecall 请求睡眠一秒
    S->>M: ecall 设置 SBI 定时器
    M-->>S: mret 返回内核
    S->>S: wfi 等待，定时器到期触发 S 态中断
    S-->>U: sret 返回睡眠调用
    U->>S: ecall 退出 sleep App
    Note right of S: 切到内核栈，保存退出状态
    Note right of S: 恢复 user_run 保存的内核现场，ret 回到 kernel_main
    S->>U: sret 启动 shutdown App
    U->>S: ecall 请求关机
    S->>M: ecall 调用 SBI 系统复位
```

## OpenSBI 从 M 态交接到 S 态

OpenSBI 将 `mstatus.MPP` 设为 S 态，将 `mepc` 设为内核入口 `_start` 的地址 `0x80200000`，然后执行 `mret`。CPU 根据这两个 CSR 切到 S 态并从 `_start` 取指。此时 `a0` 传入 hart ID，`a1` 传入设备树地址。`_start` 设置内核栈，再调用 `kernel_main()`。 [OpenSBI 的模式切换](https://github.com/riscv-software-src/opensbi/blob/v1.8.1/lib/sbi/sbi_hart.c#L714-L777) · [UCore 启动汇编](../src/arch/riscv/boot.S) · [OpenSBI 启动与 SBI 调用](02-opensbi-kernel.md)

内核通过 `trap_init()` 将 `stvec` 指向四字节对齐的 `supervisor_trap`，将 `sscratch` 清零，再建立并启用 Sv39 页表。当前内核和用户程序使用同一张页表。用户代码和常量从虚拟地址 `0x10000` 起映射为 `R+X+U`，三个 App 各有一页用户栈，从 `0x14000` 起依次映射为 `R+W+U`。内核通过 S 态可写映射访问代码和栈的后备内存。内核映射的 `U` 位为零。切换特权级时沿用这张页表，由 CPU 按当前特权级和页表权限检查访问。 [Trap 初始化](../src/arch/riscv/trap.c) · [Sv39 页表实现](../src/arch/riscv/sv39.c) · [用户区域布局](../src/user_layout.h)

## 内核从 S 态进入 U 态

SCons 将 `usr/` 中的三个 App 分别链接为 `build/usr/hello.elf`、`sleep.elf` 和 `shutdown.elf`，入口均为各自的 `user_main`。内核镜像内嵌这三份 ELF，每个 ELF 含一个只读可执行的 `PT_LOAD` 段。App 的局部可写数据使用用户栈。 [App 链接脚本](../usr/app.ld) · [ELF 装载代码](../src/user_apps.c)

启用 Sv39 后，内核依次校验 ELF、装入 `PT_LOAD` 段并清空用户栈，再用 `fence.i` 同步指令读取。内核将 ELF 头中的 `e_entry` 和当前 App 的栈顶传给 `user_run()`。汇编入口依次做以下准备。

1. 在内核栈上保存调用现场，包括返回地址 `ra`、调用时的栈指针和原来的 `sstatus`。用户程序退出时使用这份现场回到 `kernel_main()`。
2. 清除 `sstatus.SPP`，将 `sepc` 指向调用者传入的 App 入口。`sret` 用 `SPP` 决定返回的特权级，用 `sepc` 决定下一条指令的地址。这里设置的目标是 U 态入口。代码同时清除 `SPIE`、`SIE` 和 `SUM`，其中 `SUM=0` 使 S 态对用户页的读写受到限制。
3. 将保存内核现场的栈指针写入 `sscratch`，再把 `sp` 改成调用者传入的用户栈顶。清空其余通用寄存器后执行 `sret`，用户程序开始运行。 [UCore `user_run`](../src/arch/riscv/trap.S) · [RISC-V `sstatus` 与 `sscratch`](https://docs.riscv.org/reference/isa/v20260120/priv/supervisor.html)

## 用户 `ecall` 进入 S 态，换栈并保存现场

用户程序调用 `user_putchar()`、`user_sleep()`、`user_exit()` 和 `user_shutdown()`。这些函数将各自的调用编号和参数交给汇编入口 `user_syscall()`。入口把编号放进 `a7`，把参数放进 `a0`，然后执行 `ecall`。 [用户接口实现](../usr/syscall.c) · [共享调用编号](../src/syscall_ids.h) · [RISC-V `ecall` 入口](../usr/user_ecall.S)

OpenSBI 配置的 `medeleg` 将 U 态 `ecall` 委托给 S 态。硬件把原因 `8` 写入 `scause`，把 `ecall` 自身的地址保存到 `sepc`，将来源特权级记入 `SPP`，把 `SIE` 保存到 `SPIE` 再清除 `SIE`。随后 CPU 跳到 `stvec` 指定的入口，此时 `sp` 仍保存着用户栈指针。 [OpenSBI 异常委托](https://github.com/riscv-software-src/opensbi/blob/v1.8.1/lib/sbi/sbi_hart.c#L195-L230) · [RISC-V S 态 trap 规范](https://docs.riscv.org/reference/isa/v20260120/priv/supervisor.html)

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

两条路径都在内核栈上预留一个 trap frame，先保存原来的 `t0`，再用它暂存被打断时的 `sp`。U 态路径用 `csrrw t0, sscratch, zero` 取回用户栈指针，同时将 `sscratch` 清零。S 态路径则将当前 `sp` 加上帧大小，算出预留空间前的栈指针。随后两条路径汇合到 `.Lsave_trap`。 [UCore trap 汇编](../src/arch/riscv/trap.S)

1. `sd t0, TRAP_SP_OFFSET(sp)` 把被打断时的 `sp` 写入 `frame->sp`。`transfer_registers sd` 展开为一组 `sd`，保存 `ra`、`a0`、`a7` 等剩余通用寄存器。
2. 汇编读取 `sepc` 和 `sstatus`，并写到同一份 trap frame。如果来自 U 态，接着从 `user_run()` 保存的内核现场取回内核的 `gp` 和 `tp`。
3. `mv a0, sp` 把 trap frame 的地址作为参数传给 C 函数 `trap_handle()`。此时硬件寄存器 `a0` 用于传递指针，用户原来的参数已经保存在 `frame->a0`。 [帧布局](../src/arch/riscv/trap_frame.h) · [C 处理函数](../src/arch/riscv/trap.c)

以前使用 GCC 的 `interrupt("supervisor")` 属性时，编译器用进入函数时的 `sp` 压栈。U 态 trap 若直接走这个入口，保存寄存器的指令会在 `SUM=0` 时尝试写入用户页并触发页故障。现在 `.align 2` 负责入口的 4 字节对齐，汇编负责栈切换、保存和恢复现场，普通 C 函数 `trap_handle()` 负责分发。 [UCore 汇编入口](../src/arch/riscv/trap.S) · [GCC 中断函数属性](https://gcc.gnu.org/onlinedocs/gcc/RISC-V-Attributes.html) · [GNU 汇编器 RISC-V 对齐指令](https://sourceware.org/binutils/docs/as/RISC_002dV_002dDirectives.html)

## 内核请求 M 态输出字符，再回到 U 态

1. `trap_handle()` 根据 `scause=8` 和保存的 `SPP=0` 识别用户系统调用，并把 trap frame 里的 `sepc` 加 4。这样返回时会接着执行用户 `ecall` 后的指令。
2. `USER_SYS_CONSOLE_PUTCHAR` 取出保存的 `a0` 作为字符，调用 `sbi_console_write_byte()`。内核这次用 `a7` 指定 SBI Debug Console 扩展、`a6` 指定写单字节功能，执行另一条 `ecall`。这条 S 态 `ecall` 进入 M 态 OpenSBI。固件输出字符，再用 `mret` 回到内核 `ecall` 的下一条指令。
3. `trap_handle()` 将用户返回值写入 `frame->a0`。汇编回写保存的 `sepc` 和 `sstatus`，把内核栈指针重新放入 `sscratch`。随后用 `transfer_registers ld` 恢复通用寄存器，最后恢复 `t0` 和用户 `sp`，执行 `sret` 回到 U 态。 [系统调用分发](../src/arch/riscv/trap.c) · [SBI 调用实现](../src/arch/riscv/sbi.c) · [Trap 返回路径](../src/arch/riscv/trap.S)

## 用户程序通过 `sleep` 等待定时器

`user_sleep(seconds)` 将秒数放进 `a0` 发起系统调用。内核用 QEMU `virt` 的 10 MHz 时基计算到期时间，通过 SBI 设置一次性定时器，再执行 `wfi` 等待。`user_sleep(0)` 立即返回 `0`，无法用计数器表示的时长会返回负值。 [用户调用接口](../usr/syscall.h) · [定时器实现](../src/arch/riscv/timer.c)

定时器到期时，CPU 正在 S 态处理睡眠调用，所以进入的是 S 态 trap 路径，继续使用内核栈。内层 `sret` 回到等待循环，外层系统调用再把结果写进用户的 `frame->a0`，用 `sret` 回到 U 态。 [Trap 汇编](../src/arch/riscv/trap.S) · [系统调用分发](../src/arch/riscv/trap.c)

## 用户程序退出后回到 `kernel_main()`

hello App 打印后以状态 `0` 退出。sleep App 将睡眠结果转换成退出状态后调用 `USER_SYS_EXIT`。`trap_handle()` 返回 `true`，汇编跳到 `.Luser_exit`。它取出退出状态，释放本次 trap 保存的用户现场，再恢复 `user_run()` 进入 U 态前保存的内核寄存器、内核栈和 `sstatus`。此时 CPU 已在 S 态，普通的 `ret` 使用恢复后的 `ra` 回到 `kernel_main()`，记录退出状态并启动下一个 App。shutdown App 通过 `USER_SYS_SHUTDOWN` 让内核调用 OpenSBI 关机。 [用户程序](../usr/hello.c) · [退出路径](../src/arch/riscv/trap.S) · [内核启动流程](../src/kernel.c)

## 在 QEMU 中验证

在 Linux 上从仓库根目录运行以下命令。

```bash
. ./env.sh
./build.sh
./tests/boot.sh
./run.sh -d int -D build/privilege-trace.log
grep -E 'desc=(user_ecall|supervisor_ecall|s_timer)' build/privilege-trace.log
```

| 跟踪事件 | 当前启动中的含义 |
| --- | --- |
| `user_ecall`，`async:0`，原因编号 `8` | U 态 App 输出问候语，并发起退出、睡眠和关机调用。 |
| `supervisor_ecall`，`async:0`，原因编号 `9` | S 态内核调用 OpenSBI，例如串口输出、设置定时器和关机。 |
| `s_timer`，`async:1`，原因编号 `5` | 一次性定时器中断结束 sleep App 的等待。 |

串口应先显示 `Sv39 enabled`，随后打印 `Hello world`、两个 App 的成功退出状态和 `Shutdown.`。冒烟测试校验这几步的顺序。 [启动冒烟测试](../tests/boot.sh) · [QEMU 跟踪事件名称](https://github.com/qemu/qemu/blob/master/target/riscv/cpu.c)
