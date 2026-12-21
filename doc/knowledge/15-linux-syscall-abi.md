# Linux RV64 系统调用约定

UCore 已实现的调用采用 [Linux 通用调用号](https://github.com/torvalds/linux/blob/v6.12/include/uapi/asm-generic/unistd.h) 和 [RISC-V 寄存器约定](https://man7.org/linux/man-pages/man2/syscall.2.html)。[汇编入口](../../usr/user_ecall.S) 用 `a7` 传调用号，`a0`～`a5` 传参数，执行 `ecall` 后从 `a0` 取结果。

以 `user_open("note", O_WRONLY | O_CREAT)` 为例，用户库将它展开成 `openat(AT_FDCWD, "note", O_WRONLY | O_CREAT, 0666)`。此时 `a7 = 56`，`a0 = -100`，`a1` 指向文件名，`a2` 保存标志，`a3` 保存权限参数。注意 `O_RDONLY = 0`，判断访问模式时要用 `flags & O_ACCMODE`。[打开标志](../../src/open_flags.h)

## 已实现的范围

| 调用与编号 | UCore 行为 |
| --- | --- |
| getcwd 17 | 当前工作目录固定为根目录，写入 `/\0` 后返回 2 |
| getdents64 61 | 按打开的目录对象分批返回变长记录，读完返回 0 |
| openat 56、close 57、read 63、write 64 | 只支持 AT_FDCWD。可打开根目录及其下的单个文件名。支持三种访问模式和 O_CREAT、O_EXCL、O_DIRECTORY。UCFS 不保存权限位，忽略 mode |
| exit 93、exit_group 94 | 每进程只有一个线程，两者都终止当前进程 |
| nanosleep 101、sched_yield 124 | 睡眠时间由两个有符号 64 位整数表示，分别为秒和纳秒。当前没有信号打断睡眠 |
| reboot 142 | 只支持使用约定魔数请求关机 |
| getpid 172、brk 214 | 查询 PID 或调整堆顶。brk 失败时返回原堆顶 |
| clone 220 | user_fork 使用 SIGCHLD，其余参数为 0，复制地址空间 |
| execve 221 | user_exec 只传程序名，argv 和 envp 仅支持空指针或空向量 |
| wait4 260 | 等待指定子 PID 或用 −1 等待任意子进程。支持 WNOHANG，rusage 必须为空指针 |

[系统调用分发](../../src/arch/riscv/trap.c) 对未知调用返回 `-ENOSYS`。UCore 的行编辑扩展 `UCORE_SYS_SKIP_LF` 单独使用 `0x10000`，用于跨程序处理串口 CRLF。

## 返回值和等待状态

`user_syscall6` 和补零的三参数入口 `user_syscall` 保留内核返回的负错误码。[用户库](../../usr/syscall.c) 中的 open、read、write 等封装将失败转换为 −1，并把正错误码写入 `user_errno`。只有调用失败时才读取它。

`user_waitpid(pid, &status)` 通过 wait4 写回一个 32 位的 `int`。返回子 PID 后，先判断 `WIFEXITED(status)`，再用 `WEXITSTATUS(status)` 取退出码。例如退出码 7 对应状态值 0x0700。若 `WIFSIGNALED(status)` 成立，用 `WTERMSIG(status)` 取信号编号。内核将用户异常映射为信号编号供父进程读取，尚未实现信号处理器。[Linux 等待状态](https://man7.org/linux/man-pages/man2/wait.2.html)

## 工作目录和目录遍历

`user_getcwd(buf, size)` 返回包含结尾 NUL 的字节数。缓冲区不足时设置 `user_errno = ERANGE`，目标地址不可写时设置 `EFAULT`。UCFS 只有根目录，还没有 `chdir` 或每进程工作目录状态。

用 `user_open(".", O_RDONLY | O_DIRECTORY)` 打开目录，`/` 和 `..` 也指向根目录。通过 `user_getdents64(fd, buf, size)` 读取一批 [linux_dirent64 记录](https://man7.org/linux/man-pages/man2/getdents.2.html)，最后调用 `user_close(fd)`。对普通文件调用 getdents64 会得到 `ENOTDIR`，对目录调用 read 会得到 `EISDIR`。

每条记录的前 19 字节依次保存 inode 编号、目录续读位置、记录长度和类型，后面是以 NUL 结尾的文件名和填充。用户程序应使用 8 字节对齐的缓冲区，按 `d_reclen` 移动到下一条记录。例如 `.` 的长度为 24 字节，`created` 为 32 字节。不要用 `sizeof(struct linux_dirent64)` 或 `d_off` 计算下一条记录的地址。

[内核](../../src/file_io.c) 先生成 `.` 和 `..`，再按 [UCFS](13-ucfs.md) 目录槽顺序跳过空槽。只有完整复制一条记录后，才会更新打开对象的偏移。第一条记录放不下时返回 `-EINVAL`，已有记录成功交付时返回已交付的字节数。独立打开的目录各自从头遍历，fork 继承的描述符共享位置。

## 验证与迁移

运行 `./tests/syscall_abi.sh`。[测试程序](../../tests/syscall_abi.c) 直接使用 Linux 调用号，避免内核与用户库共用错误常量时漏检。运行 `./tests/user_write.sh` 可检查六个寄存器传递的完整 64 位值。

旧版用户 ELF 需要重新编译。已有 Shell 镜像不会自动更新，可按 [Shell 运行说明](14-shell.md) 创建新镜像并保留旧数据。当前只覆盖上述系统调用子集，尚不支持直接运行通用 Linux 用户程序。
