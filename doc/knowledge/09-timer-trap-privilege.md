# 用 SPP 区分定时器中断的来源

UCore 的 S 态定时器既负责在任务全部睡眠时唤醒调度器，也负责抢占用完 10 ms 时间片的用户任务。两种情况的 `scause` 都是 `0x8000000000000005`。内核通过 trap frame 中保存的 `sstatus.SPP` 区分中断发生前 CPU 在运行哪一层代码。 [Trap 分发](../../src/arch/riscv/trap.c)

## SPP 的值来自哪里

CPU 进入 S 态 trap 时，硬件将进入前的特权级写入 `sstatus.SPP`。汇编入口 `supervisor_trap` 将当时的 `sstatus` 和 `sepc` 保存到当前 trap frame，再调用 `trap_handle(frame)`。此时处理函数已经在 S 态执行，保存在 `frame->sstatus` 中的 `SPP` 仍记录这次 trap 的来源。 [Trap 汇编](../../src/arch/riscv/trap.S) · [Trap frame 定义](../../src/arch/riscv/trap_frame.h)

```c
if ((frame->sstatus & SSTATUS_SPP) != 0) {
    timer_handle_interrupt();
} else if (timer_slice_expired()) {
    task_yield();
}
```

`SSTATUS_SPP` 的值是 `1 << 8`，按位与只保留第 8 位。代码在确认 `scause` 是 S 态定时器中断后，才用这个位选择处理路径。

| 保存的 SPP | 中断发生前 | UCore 的处理路径 |
| --- | --- | --- |
| 0 | U 态 App 正在执行 | 检查当前时间片是否已到期。到期则把任务标为就绪，切回任务管理器。 |
| 1 | S 态内核正在执行 | 调用 `timer_handle_interrupt()`，处理内核定时器等待。 |

## U 态被打断时如何轮转

任务管理器在每次分派前读取时间计数器，把 SBI 定时器设置为当前时刻加 100,000 个计数。在 QEMU `virt` 的 10 MHz 时基下，这对应 10 ms。如果队首睡眠任务更早到期，就将当前时间片缩短到该时刻。若旧的定时器中断在重设后短暂保持挂起，`timer_slice_expired()` 会再次比较当前时间与截止时间，只有已到期才触发切换。 [定时器实现](../../src/arch/riscv/timer.c)

1. `task_yield()` 把被打断的任务标为就绪，切回任务管理器。用户寄存器和 `sepc` 保存在原任务的内核栈上。
2. 管理器恢复内核的根页表，按轮转顺序挑选下一个就绪任务，设置新的时间片并激活该任务的根页表。
3. 原任务再次获得 CPU 时，返回路径恢复它的 trap frame 并执行 `sret`。定时器中断保留原来的 `sepc`，任务从被打断的位置继续执行。同步的用户 `ecall` 则会把 `sepc` 加 4，从调用后的指令继续。 [任务管理器](../../src/task.c) · [用户态 ELF 装载](08-user-app-elf-loading.md)

## S 态被打断时如何完成睡眠

调用 `user_sleep()` 的任务在自己的内核栈上保存现场，标记为 `TASK_SLEEPING` 并切回任务管理器。管理器按唤醒时刻将它插入睡眠队列。只要就绪队列非空，管理器就能继续分派其他任务。

当所有任务都在睡眠时，管理器调用 `timer_wait_until()` 等待最早的截止时间。此时 `wfi` 在管理器的内核栈上执行，定时器中断保存的 `SPP` 为 1。中断处理完成后，管理器把所有已到期的任务移回就绪队列。任务再次获得 CPU 后从 `task_sleep()` 返回，随后通过 `sret` 回到用户态。 [定时器等待](03-riscv-interrupt-registers.md) · [任务队列](../../src/task.c)

运行 `./tests/user_sleep.sh` 可以观察两条路径。A 先睡两秒，B 随后睡一秒。管理器空闲等待，B 先醒并持续计算。A 到期后抢占 B 并退出，B 随后完成计算。

## 在 QEMU 中验证

睡眠测试中，任务 B 在唤醒后持续计算，任务 A 应在 B 完成前被唤醒并恢复执行。中断跟踪中的 `desc=s_timer` 表示定时器中断。

```bash
. ./env.sh
./tests/user_sleep.sh
"${QEMU:-qemu-system-riscv64}" -machine virt -bios "$UCORE_BIOS" -smp 1 -nographic -kernel build/tests/sleep.elf -icount shift=5,sleep=off -d int -D build/rr-timer.log
rg 'desc=s_timer' build/rr-timer.log
```
