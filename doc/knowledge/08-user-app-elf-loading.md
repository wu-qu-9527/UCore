# 独立用户态 ELF 的构建与装载

UCore 将 `usr/` 下的 print_a 和 print_b 分别链接成 ELF。每个文件拥有自己的符号表和入口，因此两个程序都能定义 `user_main`。任务管理器在开始轮转调度之前，将每个 ELF 装载到相应任务的独立地址空间。首次运行时使用 ELF 头的入口。 [构建配置](../../SConstruct) · [App 链接脚本](../../usr/app.ld) · [装载代码](../../src/address_space.c)

```mermaid
flowchart LR
    A["usr/ 中的两个 App"] --> B["分别链接成 build/usr/*.elf"]
    B --> C["将两份 ELF 嵌入 kernel.elf"]
    C --> D["校验 ELF 并装入 PT_LOAD"]
    D --> E["切换页表并恢复任务上下文"]
    E --> F["sret 进入 U 态"]
    F -->|时间片到期或退出| G["返回任务管理器"]
    G -->|还有就绪任务| E
    G -->|全部退出| H["内核请求 OpenSBI 关机"]
```

## 各自链接，共用系统调用 ABI

SCons 分别生成 `build/usr/print_a.elf` 和 `build/usr/print_b.elf`。每次链接只选择一个 App 的目标文件，再加入共用的系统调用封装和 `ecall` 汇编。链接脚本中的 `ENTRY(user_main)` 将本次链接所得的 `user_main` 地址写入 ELF 头的 `e_entry`。App 和内核通过共享头文件约定系统调用编号。 [App 链接脚本](../../usr/app.ld) · [系统调用汇编](../../usr/user_ecall.S) · [系统调用编号](../../src/syscall_ids.h)

内核构建时，`user_images.S` 用 `.incbin` 把两份完整 ELF 放进内核的只读数据，并为每份文件导出起止符号。内核用这些符号确定文件边界。SCons 将两个 ELF 声明为嵌入对象的依赖，App 重新链接后会重新嵌入并更新 `kernel.elf`。这样 QEMU 启动时只需加载一个内核镜像。 [构建依赖](../../SConstruct) · [镜像嵌入](../../src/user_images.S)

## 从 ELF 文件到用户映射

[`user_app_parse()`](../../src/user_apps.c) 先校验 ELF64 小端格式、RISC-V 架构、可执行文件类型和程序头表边界，再查找唯一的只读可执行 `PT_LOAD`。它确认文件偏移和大小处于文件范围内，段能放进用户代码窗口，而且 `e_entry` 指向该段中来自文件的字节。解析结果 [`struct user_image`](../../src/user_apps.h) 的 `data` 指向内嵌 ELF 中偏移为 `p_offset` 的位置。此时尚未为该任务创建页表或分配栈页。 [ELF 字段说明](01-elf-format.md)

解析成功后，[`address_space_init()`](../../src/address_space.c) 按 `p_memsz` 向上取整到 4 KiB，逐页分配并映射代码页。每次分配成功后先将物理地址记入 `code_pages`，再建立映射。这样即使映射失败，销毁地址空间时也能归还该页。内核按页从 `data` 复制共 `p_filesz` 字节，剩余部分保留页池分配时的零值。

| 用户虚拟地址范围 | 页权限 | 内容 |
| --- | --- | --- |
| `0x10000`–`0x13fff` | `R+X+U` | App 指令和只读常量，仅映射装载段覆盖的页 |
| `0x14000`–`0x14fff` | `R+W+U` | 当前 App 的栈，初始 `sp` 为 `0x15000` |

每个任务有独立的 Sv39 根页表。两个任务采用上表相同的虚拟地址布局，代码和栈分别映射到各自的物理页。各页表共享仅 S 态可访问的内核映射，内核用其中的可写映射装载代码并清零用户栈。当前格式支持一个只读可执行装载段和独立用户栈，链接脚本会拒绝非空的 `.data` 与 `.bss`。 [地址常量](../../src/user_layout.h) · [用户地址空间](../../src/address_space.c) · [App 链接约束](../../usr/app.ld)

代码复制完成后，任务管理器执行 `fence.i`，让当前 hart 后续取指能看到新写入的指令。它与建立映射时执行的 `sfence.vma` 各自解决什么问题，见 [装载时的同步顺序](11-riscv-fence-i-and-sfence-vma.md#装载时的同步顺序)。

## 任务管理与上下文切换

任务管理器按轮转顺序选择就绪任务。每个任务有独立的内核栈和用户栈，以及保存 S 态寄存器的任务上下文。分派时，管理器写入 `satp` 激活任务的根页表，执行 `sfence.vma` 使旧的地址翻译失效，再切换上下文。首次切换时，上下文的 `ra` 指向 `task_start()`，`sp` 指向该任务的内核栈顶。 [任务管理器](../../src/task.c) · [Sv39 切换](../../src/arch/riscv/sv39_mmu.c)

`task_switch(current, next)` 保存当前的 `ra`、`sp` 和 `s0`–`s11`，恢复目标上下文，再用 `ret` 继续执行。任务入口调用 `user_run(entry, stack_top)`，汇编将 ELF 的 `e_entry` 写入 `sepc`，切到用户栈并执行 `sret`。用户程序的寄存器由 trap 路径保存和恢复。 [任务切换汇编](../../src/arch/riscv/task_switch.S) · [特权级切换](07-riscv-privilege-switch.md)

两个 App 各打印 10000 次。每次分派时，管理器用 SBI 设置 10 ms 时间片。时间片到期时，trap 入口将用户寄存器和 `sepc` 保存在该任务的内核栈上。任务被重新标为就绪并切回管理器，管理器恢复内核的根页表。下次选中该任务时，管理器重新激活它的页表并恢复上下文，任务从被中断的位置继续执行。两个任务都报告退出状态后，内核调用 OpenSBI 关机。 [任务生命周期](../../src/task.c) · [系统调用分发](../../src/arch/riscv/trap.c)

## 验证

装载成功后，每个程序输出一行日志。以下是一次构建的示例。

```text
Loaded user ELF: print_a entry=0x1014c vaddr=0x10000 filesz=404B memsz=404B
```

`vaddr` 是装载段的起始虚拟地址，`entry` 是程序入口。这个例子中，CPU 从段内偏移 `0x14c` 处开始执行。`filesz` 和 `memsz` 分别是该段在文件和内存中的字节数。两者都为 404 字节，对应 `readelf` 输出中的 `0x194`，因此只映射一页代码，窗口内剩余三页未映射。

在项目根目录构建并检查 ELF 头、程序头和入口符号。两个文件各自的 `Entry point address` 应与同一文件内 `user_main` 的地址一致。两个 App 在相同的虚拟栈地址写入不同的字节，运行期间反复读回校验。冒烟测试使用 QEMU 虚拟指令计时，核对每个 ELF 装载一次、两个字符各出现 10000 次，以及两个任务经过抢占并恢复后以状态 0 退出。

```bash
. ./env.sh
./build.sh
./tests/user_apps.sh
riscv64-unknown-elf-readelf -h -l -s -W build/usr/{print_a,print_b}.elf
./tests/boot.sh
./tests/boot.sh 256
```
