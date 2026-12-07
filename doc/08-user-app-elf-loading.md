# 独立用户态 ELF 的构建与装载

UCore 将 `usr/` 下的 hello、sleep 和 shutdown 分别链接成 ELF。每个文件拥有自己的符号表和入口，因此三个程序都能定义 `user_main`。内核按固定顺序装载这些内置 App，每次从当前 ELF 头取得入口。 [构建配置](../SConstruct) · [App 链接脚本](../usr/app.ld) · [装载代码](../src/user_apps.c)

```mermaid
flowchart LR
    A["usr/ 中的三个 App"] --> B["分别链接成 build/usr/*.elf"]
    B --> C["将三份 ELF 嵌入 kernel.elf"]
    C --> D["校验 ELF 并装入 PT_LOAD"]
    D --> E["将 e_entry 交给 user_run"]
    E --> F["sret 进入 U 态"]
    F -->|退出系统调用| D
    F -->|关机系统调用| G["OpenSBI 关机"]
```

## 各自链接，共用系统调用 ABI

SCons 分别生成 `build/usr/hello.elf`、`build/usr/sleep.elf` 和 `build/usr/shutdown.elf`。每次链接只选择一个 App 的目标文件，再加入共用的系统调用封装和 `ecall` 汇编。链接脚本中的 `ENTRY(user_main)` 将本次链接所得的 `user_main` 地址写入 ELF 头的 `e_entry`。App 和内核通过共享头文件约定系统调用编号。 [App 链接脚本](../usr/app.ld) · [系统调用汇编](../usr/user_ecall.S) · [系统调用编号](../src/syscall_ids.h)

内核构建时，`user_images.S` 用 `.incbin` 把三份完整 ELF 放进内核的只读数据，并为每份文件导出起止符号。内核用这些符号确定文件边界。SCons 将三个 ELF 声明为嵌入对象的依赖，App 重新链接后会重新嵌入并更新 `kernel.elf`。这样 QEMU 启动时只需加载一个内核镜像。 [构建依赖](../SConstruct) · [镜像嵌入](../src/user_images.S)

## 从 ELF 文件到用户映射

装载器先校验 ELF64 小端格式、RISC-V 架构、可执行文件类型和程序头表边界，再查找唯一的只读可执行 `PT_LOAD`。它确认文件偏移和大小处于文件范围内，段能放进用户代码窗口，而且 `e_entry` 指向该段中来自文件的字节。随后从 `p_offset` 复制 `p_filesz` 字节，并将代码窗口剩余部分和用户栈清零。 [ELF 字段说明](01-elf-format.md) · [装载校验](../src/user_apps.c)

| 用户虚拟地址范围 | 页权限 | 内容 |
| --- | --- | --- |
| `0x10000`–`0x13fff` | `R+X+U` | App 指令和只读常量 |
| `0x14000`–`0x14fff` | `R+W+U` | hello 的栈，初始 `sp` 为 `0x15000` |
| `0x15000`–`0x15fff` | `R+W+U` | sleep 的栈，初始 `sp` 为 `0x16000` |
| `0x16000`–`0x16fff` | `R+W+U` | shutdown 的栈，初始 `sp` 为 `0x17000` |

内核通过同一物理内存的 S 态可写映射复制数据，U 态通过上表的虚拟地址访问这些页。三个 App 串行复用代码窗口，每次装载覆盖上一个 App 的代码。每个 App 都有一页独立的栈后备内存，内核在启动该 App 前清零对应页。三页栈同时映射在同一张用户页表中。内核在进入用户态前执行 `fence.i`，使当前 hart 的后续取指看到新装入的指令。当前格式支持一个只读可执行装载段和独立用户栈，链接脚本会拒绝非空的 `.data` 与 `.bss`。 [地址常量](../src/user_layout.h) · [Sv39 映射](../src/arch/riscv/sv39.c) · [App 链接约束](../usr/app.ld)

## 从入口地址切换到 U 态

`user_apps_run()` 将装载器返回的 `e_entry` 和对应的栈顶传给 `user_run(entry, stack_top)`。汇编把入口写入 `sepc`，设置用户栈并执行 `sret`。hello 打印 `Hello world` 后退出，sleep 等待一秒后退出。退出系统调用恢复内核调用现场，内核随后装载下一个 ELF。shutdown 通过系统调用让内核向 OpenSBI 请求关机。 [调度与装载](../src/user_apps.c) · [特权级切换与退出路径](07-riscv-privilege-switch.md)

## 验证

在项目根目录构建并检查 ELF 头、程序头和入口符号。三个文件各自的 `Entry point address` 应与同一文件内 `user_main` 的地址一致。冒烟测试会检查三个 App 的串口输出顺序及 QEMU 是否正常退出。

```bash
. ./env.sh
./build.sh
riscv64-unknown-elf-readelf -h -l -s -W build/usr/{hello,sleep,shutdown}.elf
./tests/boot.sh
./tests/boot.sh 256
```
