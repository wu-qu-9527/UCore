# RISC-V 函数调用约定

调用约定规定了函数参数和返回值放在哪里、函数返回前要恢复哪些寄存器，以及两边怎样使用栈。UCore 的 C 代码和手写汇编通过这套约定互相调用。当前构建使用 `-mabi=lp64`，本文以 RV64 的整数调用约定为例。 [UCore 构建配置](../../SConstruct) · [RISC-V 整数调用约定](https://riscv-non-isa.github.io/riscv-elf-psabi-doc/#_integer_calling_convention)

## 参数、返回值和寄存器

能放进一个寄存器的整数或指针参数依次用 `a0` 到 `a7`。这八个寄存器用完后，后续参数放在栈上，第一个栈参数位于被调用函数入口处的 `0(sp)`。单个寄存器能容纳的返回值放在 `a0`，需要两个寄存器的返回值可以使用 `a0` 和 `a1`。例如，调用 `task_switch(current, next)` 时，两个上下文指针分别放在 `a0` 和 `a1`。 [RISC-V 整数调用约定](https://riscv-non-isa.github.io/riscv-elf-psabi-doc/#_integer_calling_convention) · [UCore 任务切换接口](../../src/arch/riscv/task_context.h)

| 寄存器 | 用途 | 跨普通函数调用的约定 |
| --- | --- | --- |
| `zero`（`x0`） | 常量零 | 读出总是 `0`。 |
| `ra`（`x1`） | 返回地址 | `call` 会写入新的返回地址。函数再调用别人时，按需保存自己收到的 `ra`。 |
| `sp`（`x2`） | 栈指针 | 被调用函数返回时恢复到入口值。 |
| `gp`（`x3`）、`tp`（`x4`） | 全局指针、线程指针 | 固定用途，由普通函数保留。 |
| `t0`–`t6`（`x5`–`x7`、`x28`–`x31`） | 临时寄存器 | 调用者按需保留。 |
| `s0`–`s11`（`x8`–`x9`、`x18`–`x27`） | 可跨调用保留的寄存器 | 被调用者改变了哪个，就负责在返回前恢复哪个。使用帧指针时，`s0` 也记作 `fp`。 |
| `a0`–`a7`（`x10`–`x17`） | 参数寄存器，前两个也用于返回值 | 调用者按需保留。 |

**Caller-saved** 指调用者负责保留跨调用还要用的值。编译器可以把值存到栈上，转到 `s` 寄存器，或者在返回后重新计算。**Callee-saved** 指被调用者负责恢复入口时的寄存器值，调用者因此可以把跨调用的局部状态留在 `s` 寄存器里。 [RISC-V 寄存器约定](https://riscv-non-isa.github.io/riscv-elf-psabi-doc/#_integer_register_convention)

## 看一次嵌套调用

`add_after_call()` 调用 `transform()` 后还要使用原来的 `value`。

```c
extern long transform(long value);

long add_after_call(long value)
{
    return value + transform(value);
}
```

用项目的 GCC 和当前优化选项编译，可以看到下面的函数体。这里 `jr ra` 与 `ret` 的作用相同。

```asm
add_after_call:
    addi sp, sp, -16
    sd s0, 0(sp)
    sd ra, 8(sp)
    mv s0, a0
    call transform
    ld ra, 8(sp)
    add a0, a0, s0
    ld s0, 0(sp)
    addi sp, sp, 16
    jr ra
```

1. 栈向低地址增长。函数先把 `sp` 减 16 来分配栈帧，再把旧的 `s0` 和 `ra` 写入该帧。标准 ABI 要求 `sp` 保持 16 字节对齐。在分配前，当前 `sp` 下方的空间可能被中断处理程序使用。 [RISC-V 栈约定](https://riscv-non-isa.github.io/riscv-elf-psabi-doc/#_integer_calling_convention)
2. `mv s0, a0` 保存原参数。`call transform` 将它自己的返回点写入 `ra`，而 `transform()` 返回时应保留 `s0`。这样 `a0` 放着它的结果时，原来的 `value` 仍能从 `s0` 取到。
3. 函数把两者相加到 `a0`，恢复自己入口时的 `ra`、`s0` 和 `sp`，再跳回调用者。这里 `add_after_call()` 同时是上一级的被调用者和 `transform()` 的调用者。

## 为什么 `task_switch()` 保存这些寄存器

任务管理器调用 `task_switch(&manager_context, &task->context)` 前，编译器已经按普通函数调用的规则处理了跨调用的临时值。切换汇编将 `ra`、`sp`、`s0`–`s11` 写入 `a0` 指向的上下文，再从 `a1` 指向的上下文恢复同一组寄存器。`s0`–`s11` 让目标任务继续使用它挂起前的局部状态，`sp` 指向目标任务的内核栈，`ret` 按恢复后的 `ra` 决定从哪里继续。 [任务管理器](../../src/task.c) · [切换汇编](../../src/arch/riscv/task_switch.S)

第一次运行时，任务管理器把目标 `ra` 预填为 `task_start`，把 `sp` 预填为该任务的内核栈顶。已经运行过的任务恢复它上次挂起时的 `ra` 和 `sp`。切换过程在 S 态执行，用户寄存器和用户 PC 已由 trap 入口保存在该任务的内核栈上。稍后 trap 返回路径再恢复用户现场并执行 `sret`。 [任务初始化](../../src/task.c) · [Trap 汇编](../../src/arch/riscv/trap.S) · [特权级切换](07-riscv-privilege-switch.md)

## 从 `call` 到 `ecall`

在 `usr/user_ecall.S` 中，`user_syscall(number, arg0, arg1, arg2)` 先按 C 调用约定收到 `a0 = number`、`a1 = arg0`、`a2 = arg1` 和 `a3 = arg2`。汇编再用 `mv a7, a0`、`mv a0, a1`、`mv a1, a2` 和 `mv a2, a3` 把值摆到 UCore 系统调用要求的位置，然后执行 `ecall`。 [用户系统调用入口](../../usr/user_ecall.S) · [UCore 系统调用编号](../../src/syscall_ids.h)

| 调用边界 | 参数如何传入 | 执行完怎样继续 |
| --- | --- | --- |
| 普通 C 函数调用 | 参数依次放到 `a0`–`a7`，必要时用栈。 | `ret` 跳到 `ra`，常见单值结果在 `a0`。 |
| UCore 用户系统调用 | `a7` 是调用号，`a0`、`a1` 和 `a2` 是参数。 | 对可返回的调用，内核把结果写入保存的 `a0`，再用 `sret` 回到用户 `ecall` 的下一条指令。 |
| 内核调用 OpenSBI | `a7` 是扩展编号，`a6` 是功能编号，参数用 `a0`–`a5`。 | 固件用 `mret` 回到内核，`a0` 返回状态码，`a1` 返回结果。 |

定时器中断可以发生在任意指令处，此时 `a` 和 `t` 寄存器也可能还有有效值。UCore 的汇编 trap 入口保存被打断的通用寄存器、`sepc` 和 `sstatus`，之后才调用 C 的 `trap_handle()`。这份 trap frame 用于恢复被打断的指令流。 [Trap 入口](../../src/arch/riscv/trap.S) · [中断的来源和调度](09-timer-trap-privilege.md) · [SBI 寄存器约定](https://docs.riscv.org/reference/sbi/v3.0/binary-encoding.html)

## 在反汇编中核对

在 Linux 上从仓库根目录运行以下命令。`task_switch` 中可以找到以 `a0` 为基址的一组 `sd`、以 `a1` 为基址的一组 `ld`，以及末尾的 `ret`。用户 ELF 里的 `user_syscall` 则展示了把 C 参数搬到系统调用寄存器的寄存器搬移指令。

```bash
. ./env.sh
./build.sh
./tests/user_apps.sh
riscv64-unknown-elf-objdump -d --disassemble=task_switch build/kernel.elf
riscv64-unknown-elf-objdump -d --disassemble=user_syscall build/tests/process_parent.elf
```
