#ifndef UCORE_SYSCALL_IDS_H
#define UCORE_SYSCALL_IDS_H

/*
 * Linux RV64 系统调用号。执行 ecall 前，a7 放调用号，参数按下列顺序放入 a0～a5。
 * 这里描述内核直接写回 a0 的结果。除 brk 外，失败返回负 errno，未知调用返回 -ENOSYS。
 * 用户库再将负错误码转换为 -1，并设置 user_errno。
 */
enum {
    /* getcwd(buf, size) 写入当前目录（目前固定为 /），返回包含结尾 NUL 的字节数。 */
    USER_SYS_GETCWD = 17,

    /* openat(dirfd, path, flags, mode) 返回新 fd。仅支持 AT_FDCWD，UCFS 不保存 mode。 */
    USER_SYS_OPENAT = 56,
    /* close(fd) 释放当前进程的描述符，成功返回 0。 */
    USER_SYS_CLOSE = 57,
    /* getdents64(fd, buf, size) 返回完整目录项的总字节数，目录末尾返回 0。
     * 每条记录长度可变，用户程序按 linux_dirent64.d_reclen 找到下一条。 */
    USER_SYS_GETDENTS64 = 61,
    /* read(fd, buf, count) 返回实际读入的字节数，文件末尾返回 0。 */
    USER_SYS_READ = 63,
    /* write(fd, buf, count) 返回实际写出的字节数，可能小于 count。 */
    USER_SYS_WRITE = 64,

    /* exit(status) 结束当前线程，退出码取 status 的低 8 位，不返回。 */
    USER_SYS_EXIT = 93,
    /* exit_group(status) 结束整个进程。当前每个进程只有一个线程，与 exit 行为相同。 */
    USER_SYS_EXIT_GROUP = 94,
    /* nanosleep(req, rem) 按 req 指定的秒和纳秒睡眠。成功返回 0，不改写 rem。 */
    USER_SYS_NANOSLEEP = 101,
    /* sched_yield() 主动让出 CPU，再次获得调度时返回 0。 */
    USER_SYS_SCHED_YIELD = 124,
    /* reboot(magic1, magic2, cmd, arg) 仅支持 POWER_OFF，忽略 arg，成功时不返回。 */
    USER_SYS_REBOOT = 142,
    /* getpid() 返回当前进程的 PID。 */
    USER_SYS_GETPID = 172,

    /* brk(addr) 返回实际堆顶。传 0 可查询堆顶，调整失败时返回原堆顶。 */
    USER_SYS_BRK = 214,
    /* clone(SIGCHLD, 0, 0, 0, 0) 实现 fork。父进程得到子 PID，子进程得到 0。 */
    USER_SYS_CLONE = 220,
    /* execve(path, argv, envp) 替换当前程序，成功后从新入口执行。
     * argv 和 envp 只接受空指针或首项为 NULL 的空向量。 */
    USER_SYS_EXECVE = 221,
    /* wait4(pid, status, options, NULL) 返回回收的子 PID，pid 为 -1 时等待任意子进程。
     * status 可为 NULL，否则写回 32 位编码状态。指定 WNOHANG 且子进程尚未退出时返回 0。 */
    USER_SYS_WAIT4 = 260,

    /* socket(domain, type, protocol) 仅支持 AF_INET + SOCK_DGRAM (UDP / ICMP)。 */
    USER_SYS_SOCKET = 198,
    /* bind(fd, addr, addrlen) 绑定本地 IPv4 地址和端口。 */
    USER_SYS_BIND = 200,
    /* sendto(fd, buf, len, flags, dest_addr, addrlen) 发送数据报。 */
    USER_SYS_SENDTO = 206,
    /* recvfrom(fd, buf, len, flags, src_addr, addrlen) 接收数据报。 */
    USER_SYS_RECVFROM = 207,
    /* setsockopt(fd, level, optname, optval, optlen) 仅支持 SOL_SOCKET/SO_RCVTIMEO。 */
    USER_SYS_SETSOCKOPT = 208,
};

/* UCore 私有调用 skip_lf(fd)，成功返回 0。行编辑器读到 CR 后设置此标记，
 * 让下一次控制台读取跳过紧随的 LF，避免把 CRLF 当作两次回车。 */
#define UCORE_SYS_SKIP_LF 0x10000

#endif
