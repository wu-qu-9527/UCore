# 从串口启动磁盘程序

## 在 Linux 上运行

在仓库根目录运行 [`./run.sh`](../../run.sh)。脚本构建独立内核 `build/shell.elf`，首次运行会新建 `build/shell.raw`。看到 `ucore> ` 后可输入命令。原来的 `./shell.sh` 入口仍可使用。

可追加 QEMU 参数，例如 `./run.sh -m 256`。要运行没有初始用户任务的内核，先执行 `./build.sh`，再执行 `./run.sh --kernel`。

| 输入 | 行为 |
| --- | --- |
| `help` | 显示内建命令与外部程序的用法 |
| [`pwd`](../../usr/pwd.c) | 调用 getcwd 显示工作目录，当前为 `/` |
| [`ls`](../../usr/ls.c) | 调用 getdents64 分批读取当前目录，按目录顺序每行显示一个文件名，跳过以点开头的条目 |
| `hello` | 从 UCFS 装载并运行问候程序 |
| `save` | 在 `note> ` 后输入一行文字，写入根目录文件 `note` |
| `show` | 读出上一次保存的笔记 |
| `exit` | 结束 Shell，内核回收任务、复位设备并关机 |

试着执行 `save`，输入 `hello disk`，然后执行 `exit`。再次运行 `./run.sh` 并输入 `show`，应看到 `hello disk`。笔记按字节计长，最多 127 字节。保存时写入固定大小的记录，首字节是长度，余下 128 字节是以零结尾的文本和填充。覆盖短文本时不会显示旧后缀。

`ls` 和 `pwd` 都是 UCFS 上的外部程序。脚本保留已有镜像。重新编译程序不会自动替换镜像中的文件。需要测试新程序时，指定一个尚不存在的新文件名。

```bash
./build.sh build/disk/hello build/disk/save build/disk/show build/disk/ls build/disk/pwd
cc -std=c11 -Wall -Wextra -O2 tools/mkfs.c -o build/mkfs
python3 tools/image.py build/new.raw hello=build/disk/hello save=build/disk/save show=build/disk/show \
    ls=build/disk/ls pwd=build/disk/pwd
./run.sh build/new.raw
```

显式指定的镜像将以可写方式挂载。用 `./run.sh --no-disk` 可单独测试内建命令。当前每行只接受一个命令名，支持 ASCII 字母、数字、点、下划线和连字符，最长 31 字节。行编辑按字节处理退格。首版不解析参数、管道、重定向或后台任务。

## 输入如何到达前台程序

1. [用户态行编辑器](../../usr/line.c) 从 fd 0 逐字节读取，向 fd 1 回显。原始输入由 [DBCN](02-opensbi-kernel.md) 填入内核环形缓冲区，成功复制到用户地址后才消费。
2. 缓冲区为空时，读者进入 [输入等待队列](../../src/task.c)。有读者等待时，调度器把 10 ms 轮询期限与睡眠、时间片期限合并。所有任务都阻塞时，定时器仍可唤醒 `wfi`。
3. `CRLF` 可能被两个进程分别读到。行编辑器遇到 CR 时主动请求忽略紧随的一个 LF。标志保存在共享输入对象中，随 `fork` 和 `exec` 保留。普通 `read` 不主动合并换行。
4. [Shell](../../usr/shell.c) 解析命令，内建命令由自身处理。外部命令走 `fork → exec → waitpid`。父进程在等待期间不读取键盘。子进程执行失败会打印错误并以 127 退出，父进程用 `WEXITSTATUS` 取出正常退出码，异常终止时报告 `128 + WTERMSIG(status)`，随后再次显示提示符。

## 文件和进程的边界

每个任务有 16 个 [fd 槽位](../../src/fd.h)。初始的 0、1、2 分别为标准输入、标准输出、标准错误。独立打开同一文件会得到独立偏移，子进程继承的 fd 则与父进程共享打开对象及偏移。进程退出时释放引用，无需等待父进程调用 `waitpid`。

[系统调用封装](../../usr/syscall.h) 提供 `user_open`、`user_read`、`user_write_fd` 和 `user_close`。打开时从 `O_RDONLY`、`O_WRONLY`、`O_RDWR` 中选一个。加上 `O_CREAT` 可创建文件，已有文件不会截断。再加 `O_EXCL` 时，文件已存在会报错。`user_write` 默认写 fd 1。返回 −1 表示失败，短读写按成功交付的字节推进偏移，读到 EOF 返回 0。

交互内核只内嵌 Shell。外部程序来自 [UCFS](13-ucfs.md)，使用去除调试信息的 ELF 副本。文件最大为 32 KiB，装载后的虚拟地址窗口为 64 KiB。[解析器](../../src/user_apps.c) 通过带长度的读取接口取得文件头和程序头，[地址空间模块](../../src/address_space.c) 再按页读取各段。替换成功前始终保留旧映像。进程测试内核仍能执行专用内嵌样例。

## 自动验证

- [`./tests/input.sh`](../../tests/input.sh) 验证原始字节、等待与唤醒、行编辑及输入错误恢复。
- [`./tests/files.sh`](../../tests/files.sh) 验证用户文件访问和共享偏移。
- [`./tests/disk_exec.sh`](../../tests/disk_exec.sh) 验证内存耗尽回滚、执行替换、异常与重复回收。
- [`./tests/shell.sh`](../../tests/shell.sh) 独立准备镜像，运行无盘、可写和只读交互测试，核对命令回显和程序输出，并比较只读启动前后的完整镜像。
