# UCore 文档

[开发规划](planning/plan.md) 按依赖顺序列出接下来的实现和验收目标。[后续优化](planning/todo.md) 记录暂缓的改进及重新评估的条件。

## 知识点

| 主题 | 文章 |
| --- | --- |
| 构建与启动 | [01 ELF 格式解析](knowledge/01-elf-format.md) · [02 OpenSBI 与 UCore 的调用](knowledge/02-opensbi-kernel.md) |
| 内存管理 | [05 DTB 与 FDT](knowledge/05-dtb-and-fdt.md) · [04 Sv39 内存管理](knowledge/04-sv39-memory-management.md) |
| 用户程序 | [08 独立用户态 ELF 的构建与装载](knowledge/08-user-app-elf-loading.md) · [07 RISC-V 特权级切换](knowledge/07-riscv-privilege-switch.md) |
| 中断与调度 | [03 RISC-V 中断、Trap 与定时器](knowledge/03-riscv-interrupt-registers.md) · [09 用 SPP 区分定时器中断的来源](knowledge/09-timer-trap-privilege.md) |
| C 与汇编 | [06 C++ 内联汇编与 UCore 的 RV64 用法](knowledge/06-cpp-inline-assembly.md) · [10 RISC-V 函数调用约定](knowledge/10-riscv-calling-convention.md) |
| 地址转换与取指 | [11 RISC-V 的 `fence.i` 与 `sfence.vma`](knowledge/11-riscv-fence-i-and-sfence-vma.md) |
