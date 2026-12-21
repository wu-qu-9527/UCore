# OpenSBI 与 UCore 的调用

SBI（Supervisor Binary Interface）定义了内核调用固件服务的接口。UCore 在 QEMU `virt` 上使用 OpenSBI 实现这套接口。启动时 OpenSBI 将执行权交给 UCore，运行时 UCore 通过 SBI 输出日志、设置定时器和关机。 [RISC-V SBI 规范](https://docs.riscv.org/reference/sbi/v3.0/index.html)

## OpenSBI 启动内核

QEMU 加载 `build/kernel.elf`，把内核镜像的最低加载地址交给 OpenSBI 作为下一阶段地址。当前链接布局中，该地址和 `_start` 一样，都是 `0x80200000`。OpenSBI 在机器模式（M-mode）完成初始化，将下一阶段地址写入 `mepc`，再用 `mret` 进入运行在监管模式（S-mode）的 UCore。 [ELF 格式解析](01-elf-format.md) · [OpenSBI 模式切换实现](https://github.com/riscv-software-src/opensbi/blob/v1.8.1/lib/sbi/sbi_hart.c)

进入 `_start` 后，启动汇编把 `sp` 设为链接脚本定义的 `__stack_top`，再调用 `kernel_main()`。 [启动汇编](../../src/arch/riscv/boot.S) · [链接脚本](../../src/arch/riscv/kernel.ld)

## 内核调用 OpenSBI

执行 `ecall` 前，S-mode 内核用 `a7` 指定扩展编号（EID），用 `a6` 指定该扩展内的函数编号（FID），用 `a0` 至 `a5` 传递参数。在当前环境中，`ecall` 将控制权交给 M-mode 的 OpenSBI。调用返回时，`a0` 是状态码（`0` 表示成功），`a1` 是结果值。 [SBI 调用约定](https://docs.riscv.org/reference/sbi/v3.0/binary-encoding.html)

| 操作 | `a7` 扩展编号 | `a6` 函数编号 | 参数和行为 |
| --- | --- | --- | --- |
| 写入调试控制台 | `0x4442434E`（DBCN） | `2` | `a0` 是要写入的字节。内核逐字节输出问候语。 [调试控制台规范](https://docs.riscv.org/reference/sbi/v3.0/ext-debug-console.html) |
| 设置定时器 | `0x54494D45`（TIME） | `0` | RV64 上的 `a0` 是以 `time` 计数器为单位的绝对触发时间。 [定时器规范](https://github.com/riscv-non-isa/riscv-sbi-doc/blob/master/src/ext-time.adoc) |
| 关机 | `0x53525354`（SRST） | `0` | `a0 = 0` 表示关机，`a1 = 0` 表示未指定原因。关机成功时调用不会返回。 [系统重置规范](https://docs.riscv.org/reference/sbi/v3.0/ext-sys-reset.html) |

`sbi_set_timer()` 返回 `a0` 中的 SBI 状态，供定时器代码检查。若关机请求失败并返回，`kernel_main()` 会结束，启动汇编随后进入 `wfi` 等待循环。 [SBI 实现](../../src/arch/riscv/sbi.c) · [定时器实现](../../src/arch/riscv/timer.c) · [启动汇编](../../src/arch/riscv/boot.S)

## 在 QEMU 里核对调用流程

在 Linux 上从仓库根目录运行以下命令。

```bash
./build.sh
./run.sh --kernel
```

在 Windows 上从仓库根目录运行对应的 PowerShell 命令。

```powershell
. .\env.ps1
.\build.ps1
.\run.ps1
```

OpenSBI 的启动日志会显示 `Next Address` 为 `0x80200000`，`Next Mode` 为 `S-mode`。默认内核完成设备初始化后输出 `Shutdown.`，通过 SRST 让 QEMU 关机。

## 调试控制台输入

[DBCN 读取调用](https://docs.riscv.org/reference/sbi/_attachments/riscv-sbi.pdf#page=52) 用功能号 1。UCore 在 RV64 上把字节上限和内核缓冲区的物理地址分别传入 `a0`、`a1`，`a2` 置零。返回时先检查 `a0` 中的错误码，再取 `a1` 中的实际字节数。计数为零表示当前无输入。收到字节值 0 时，计数仍然会增加。运行 `./tests/input.sh` 可以验证这两种情况。
