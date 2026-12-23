# UCore 网络支持规划（VirtIO-Net、ICMP 与 UDP）

**状态**　仅规划，尚未开始编码。拟作为第八阶段在 `feat/net-icmp-udp` 分支上按里程碑推进。

**验收目标**　在 QEMU `virt` 上挂接现代 `virtio-net-device` 后，内核完成网卡初始化、ARP 解析与 IPv4 收发；支持双向 ICMP Echo（响应外部 ping 与主动发送 ping）以及 UDP 数据报收发（经由 `fd` 与 Linux RV64 socket 系统调用暴露给用户态）。未挂网卡时，现有无盘/有盘启动与全部回归测试保持不变。

## 当前起点与约束

- **MMIO 与设备树**　[fdt.c](../../src/arch/riscv/fdt.c) 与 [sv39.c](../../src/arch/riscv/sv39.c) 已解析并映射全部 `virtio,mmio` 窗口至 `[0x40000000, 0x40200000)`。当前 QEMU `virt` 提供 8 个 4 KiB 窗口（`0x10001000`～`0x10008000`），块设备使用 `virtio-mmio-bus.0`（`0x10001000`），网卡可使用 `virtio-mmio-bus.1`（`0x10002000`）。
- **VirtIO 复用边界**　[virtio_mmio.c](../../src/virtio_mmio.c) 目前只识别块设备（`DeviceID = 2`），内部保存单个静态队列状态。网卡（`DeviceID = 1`）需要独立的收发双队列与公共 MMIO 辅助函数。
- **中断与轮询模型**　内核尚未接入 PLIC 外部中断控制器。终端输入（[task.c](../../src/task.c) 的 `poll_input()`）采用有读者时合并 10 ms 轮询期限的做法。首版网络栈沿用**轮询 + 定时唤醒**，不把 PLIC 引入为前置依赖。
- **内存与对象生命周期**　内核采用单 hart 串行执行模型。[page_pool.h](../../src/page_pool.h) 管理 4 KiB 恒等映射物理页，[kernel.c](../../src/kernel.c) 在关机前校验 `free_before_devices == page_pool_available()`。所有已发布给 VirtIO 设备的 DMA 页，只有在复位确认成功后才能回收。
- **描述符与系统调用 ABI**　[fd.h](../../src/fd.h) 中的 `struct open_file` 已通过引用计数覆盖 `fork`、`exec`、关闭与异常退出回收。[trap.c](../../src/arch/riscv/trap.c) 已实现 6 参数 Linux RV64 系统调用分发（见 [Linux RV64 ABI](../knowledge/15-linux-syscall-abi.md)）。
- **Shell 与磁盘程序限制**　当前 `execve` 拒绝非空 `argv`（`-E2BIG`），[shell.c](../../usr/shell.c) 只接受无参数的单个程序名；[UCFS v1](../../src/ucfs_format.h) 单文件上限为 32 KiB（`MAX_FILE_SIZE = 8 * 4096`）。用户态网络验证程序需在此约束内设计。

## 模块分层与目录建议

协议栈与硬件驱动通过 `struct net_device` 解耦（对应块设备的 [block.h](../../src/block.h)），使 Ethernet/ARP/IPv4/ICMP/UDP 全部可以在宿主机用模拟设备做确定性单元测试，不依赖 QEMU 或 RISC-V 寄存器。

| 模块路径（规划） | 职责 | 依赖 |
| --- | --- | --- |
| `src/net_dev.h` | 抽象 `struct net_device`（`mac[6]`、`mtu`、`link_up`、`send`、`poll_rx`） | 无（纯 C） |
| `src/virtio_mmio.c` / `src/virtio_mmio.h` | 提取共享 MMIO 寄存器、窗口校验、复位、特性读写与队列地址写入 | `mmio.h`、`timer.h` |
| `src/virtio_net.c` / `src/virtio_net.h` | 现代 `virtio-net-device` 探测、特性协商、RX/TX 双队列与安全复位 | `virtio_mmio`、`page_pool.h`、`net_dev.h` |
| `src/net/byteorder.h` | 显式大端 `get_be16/32`、`put_be16/32`（风格对齐 [ucfs_format.h](../../src/ucfs_format.h)） | 无 |
| `src/net/checksum.c` / `checksum.h` | RFC 1071 校验和及 IPv4/UDP 伪首部校验和 | 无 |
| `src/net/eth.c` / `arp.c` / `ipv4.c` | 二层帧、ARP 表与解析、IPv4 校验与子网/网关下一跳 | `net_dev.h`、`byteorder.h`、`checksum.h` |
| `src/net/icmp.c` | ICMP Echo Request/Reply 收发与匹配队列 | `ipv4.c`、`checksum.h` |
| `src/net/udp.c` | 固定容量 UDP 端点表、端口分配、有界接收队列 | `ipv4.c`、`checksum.h` |
| `src/net/net.c` / `src/net/net.h` | 静态 IP 配置、固定包缓冲池、统一 `net_poll()` 入口与统计计数 | 上述 `src/net/*` |
| `src/net_socket.c` / `src/net_socket.h` | 对接 `fd`、用户内存复制（`copy_from_user`/`copy_to_user`）与等待唤醒 | `fd.h`、`user_memory.h`、`task.h`、`net/` |

## 关键设计决策

1. **VirtIO-Net 特性与头长度**　遵循 [VirtIO 1.2 §5.1](https://docs.oasis-open.org/virtio/virtio/v1.2/virtio-v1.2.html)。必须协商 `VIRTIO_F_VERSION_1`（第 32 位）；按需协商 `VIRTIO_NET_F_MAC`（第 5 位）和可选的 `VIRTIO_NET_F_STATUS`（第 16 位）。首版**不协商** `CSUM`、`GUEST_CSUM`、`MRG_RXBUF`、`CTRL_VQ` 及 GSO/TSO/多队列特性。注意：启用 `VIRTIO_F_VERSION_1` 后，`virtio_net_hdr` 固定为 **12 字节**（包含末尾的 `num_buffers` 字段），即使未协商 `MRG_RXBUF` 也必须按 12 字节处理。
2. **DMA 页布局与复位隔离**　RX 队列（queue 0）和 TX 队列（queue 1）各使用独立的描述符表页、可用环页、已用环页与收发缓冲页。每条缓冲固定容纳 12 字节头部 + 最多 1514 字节以太网帧（2048 字节槽位或一页一槽，优先选择最易审计的布局）。关机或异常中止时先禁止提交并执行 `reset_device()`；复位超时时隔离全部已发布页，禁止归还页池。
3. **静态网络配置（首版不做 DHCP）**　默认匹配 QEMU 用户模式网络（`-netdev user`）：本机 IP `10.0.2.15`、掩码 `255.255.255.0`、网关 `10.0.2.2`。提供 `net_configure()` 供测试注入其他地址。
4. **ARP 未命中处理**　维护固定容量 ARP 缓存（例如 8～16 项）及老化时间。发送遇到未命中时发起 ARP Request，并允许少量待发队列或由调用方在等待期内重试，同时限制重试次数与总超时，防止无限阻塞或静默丢弃首包。
5. **IPv4 与分片边界**　接收时校验 `version == 4`、`IHL >= 5`、`ihl_bytes <= total_len <= frame_payload_len` 与头部校验和。首版不支持 IP 分片重组：检测到 `MF` 位或非零分片偏移时直接丢弃并计入统计。拒绝向广播地址发送的 ICMP Echo Request，避免广播放大。发送固定 `IHL = 5`、默认 `TTL = 64`。
6. **UDP 校验和与零长度数据报**　按 RFC 768：接收方遇到 UDP 校验和字段为 `0` 时视为 IPv4 下“未计算校验和”并放行；发送方必须计算校验和，结果为 `0x0000` 时写入 `0xFFFF`。正确支持 0 字节负载的合法 UDP 数据报。
7. **系统调用 ABI 选择**　沿用 Linux RV64 编号（[unistd.h](https://github.com/torvalds/linux/blob/v6.12/include/uapi/asm-generic/unistd.h)）：
   - `socket`（198）：仅支持 `AF_INET (2)`、`SOCK_DGRAM (2)`，协议支持 `0` / `IPPROTO_UDP (17)` 及用于用户态 ping 的 `IPPROTO_ICMP (1)`（Linux 非特权 ICMP socket 语义，避免引入原始套接字）。
   - `bind`（200）：绑定本地端口与地址（`0.0.0.0` 或本机 IP，端口 0 表示分配临时端口 `49152`～`65535`）。
   - `sendto`（206）/ `recvfrom`（207）：支持 `MSG_DONTWAIT`；未绑定 UDP 套接字首次 `sendto` 自动分配临时端口。
   - `setsockopt`（208）：最小子集，仅支持 `SOL_SOCKET` + `SO_RCVTIMEO`（设置 `recvfrom` 超时时间，避免 `ping` 或 UDP 接收无限挂起）。
   - `close`（57）：复用现有 [fd.c](../../src/fd.c)，为 `enum file_kind` 新增 `SOCKET`，使 `fork`、`exec` 与任务退出自动管理引用计数。
8. **轮询调度集成**　当网卡处于运行态时，任务管理器主循环每次迭代调用 `net_poll()`，保证即便当前没有任务等待 socket（例如 Shell 停留在 `ucore> `），系统仍能及时应答外部 ARP Request 与 ICMP Echo Request。存在等待网络的 `TASK_NET` 任务或运行态网卡时，将轮询截止时间（如 10 ms）合并入 `wakeup`，防止 `wfi` 长期不醒。
9. **无 `argv` 约束下的测试程序**　首版磁盘程序（如 `ping`、`udp_probe`）保持零参数入口，使用预设目标或从标准输入读取参数（类似 [save.c](../../usr/save.c) / [show.c](../../usr/show.c)），并检查 strip 后体积不超过 UCFS 的 32 KiB 上限。Shell 命令行参数解析另行规划。
10. **QEMU 测试方案（免 root、可复现）**
    - **帧级自动化测试**：使用 QEMU `-netdev stream` / `-netdev socket` 连接到宿主机 Python 对端脚本（4 字节大端长度前缀帧）。可精确构造和校验 ARP、ICMP Echo 双向往返、UDP 收发、错误校验和、截断帧、IP 分片、广播 ping 等全部边界，完全不依赖 root、TUN/TAP 或外网连通性。
    - **交互式/用户态网络测试**：在 `run.sh` / `shell.sh` 中增加可选 `--net` 参数（默认 `-netdev user,id=net0 -device virtio-net-device,netdev=net0,bus=virtio-mmio-bus.1`），用于手工测试与基于 `hostfwd=udp::PORT-:PORT` 的 UDP 互操作。注意：QEMU slirp 默认会响应发往网关 `10.0.2.2` 的 ICMP Echo，但向外部主机转发 ICMP 依赖宿主机权限（如 `ping_group_range`），自动化回归不依赖外网 ping。

## 里程碑与实现顺序

每个编号建议对应一个可独立构建和验证的提交。

| 阶段 | 范围 | 产出 |
| --- | --- | --- |
| A · 8.1～8.4 | 驱动与测试环境 | 复用 MMIO 辅助、探测并启动 `virtio-net-device`、帧级收发与复位回收 |
| B · 8.5～8.9 | 纯 C 协议栈 | 校验和、Ethernet、ARP、IPv4、ICMP、UDP 及宿主机单元测试 |
| C · 8.10～8.13 | 内核接入 | 包循环与调度轮询、`SOCKET` 描述符、Linux RV64 socket 系统调用 |
| D · 8.14～8.16 | 用户程序与端到端验证 | 用户库封装、ICMP/UDP 磁盘程序、自动化 QEMU 回归与文档补齐 |

### A. VirtIO-Net MMIO 驱动

#### 8.1 准备独立的网络测试环境

- [x] 新增 `tests/net.sh`（参考 [storage.sh](../../tests/storage.sh)），自动构建内核并在 `build/tests/net.XXXXXXXX/` 下保留本轮日志与 DTS。
- [x] 在同时挂载 `virtio-blk-device`（bus 0）与 `virtio-net-device`（bus 1，`-global virtio-mmio.force-legacy=false`）时导出 DTB/DTS，核对窗口地址与数量。
- [x] 准备轻量宿主机 Python 帧对端辅助工具，支持通过 QEMU socket/stream netdev 收发原始以太网帧，设置严格超时并在退出时回收 QEMU 进程。
- **验收**　无网卡启动输出 `VirtIO net device absent`；挂网卡后不依赖 root 即可完成启动并正常关机。

#### 8.2 提取共享 MMIO 辅助并探测网卡

- [x] 从 [virtio_mmio.c](../../src/virtio_mmio.c) 提取窗口校验、寄存器偏移、设备复位、特性读写与队列地址写入等通用函数，保持现有块设备接口和语义不变。
- [x] 在 `src/virtio_net.c` 中探测 `VIRTIO_DEVICE_NET (1)` 与现代版本 `2`。在 `kernel_main()` 中与块设备并列初始化。
- **验收**　扩展 [virtio_mmio.c](../../tests/virtio_mmio.c) 覆盖空槽、旧版设备、块设备与网卡共存时的选择顺序；`tests/storage.sh` 与 `tests/storage_persist.sh` 全部通过。

#### 8.3 特性协商与 RX/TX 双队列初始化

- [x] 协商 `VIRTIO_F_VERSION_1`、`VIRTIO_NET_F_MAC` 及可选 `VIRTIO_NET_F_STATUS`；通过 `ConfigGeneration` 重试一致读取 6 字节 MAC 地址。
- [x] 建立 queue 0（receiveq）与 queue 1（transmitq），各队列大小取 2 的幂且检查 `QueueNumMax`；按 12 字节 `virtio_net_hdr` + 最大帧长准备并预先投递 RX 缓冲。
- [x] 统一实现 `virtio_net_stop()`：先禁止收发，再复位设备；只有复位成功后才逆序归还全部队列与缓冲页，超时则隔离。
- **验收**　宿主机测试逐页注入分配失败、特性拒绝、队列过小、MAC 读取代次抖动与复位超时；QEMU 启动报告 `VirtIO net mac=...` 与 `VirtIO net queues ready`，关机后页池可用页数恢复。

#### 8.4 打通原始以太网帧收发

- [x] 实现 `virtio_net_send()`（填充 12 字节全零头、写屏障、通知 queue 1、带超时等待完成并回收）和 `virtio_net_poll_rx()`（检查 queue 0 已用环、校验长度至少覆盖 12 字节头 + 14 字节以太网头、向上层交付帧数据后立即重新投递该 RX 缓冲）。
- [x] 导出 `struct net_device virtio_net_device(void)`。检查异常事件（配置变更、`DEVICE_NEEDS_RESET`、`FAILED`）及索引回绕。
- **验收**　QEMU 对接 Python 对端，连续发送/接收超过队列长度的帧（覆盖环回绕），验证长度边界、超长帧丢弃与零泄漏关机。

### B. 协议栈（纯 C、宿主机可测）

#### 8.5 字节序、校验和与统计框架

- [x] 新增 `src/net/byteorder.h`、`src/net/checksum.c` / `.h` 与基础统计结构（RX/TX 帧数、丢包原因、校验和错误、ARP 命中/未命中）。
- **验收**　宿主机单元测试覆盖 RFC 1071 奇偶长度、进位折叠、全 1 互补（`0x0000` 与 `0xFFFF`）、伪首部校验和及已知抓包样例。

#### 8.6 Ethernet II 与静态配置

- [x] 实现 `src/net/eth.c`：解析与构造 14 字节以太网头，过滤目的 MAC（仅接受本机单播与广播），按 EtherType 分发 `ARP (0x0806)` 与 `IPv4 (0x0800)`。
- [x] 实现静态配置接口 `net_configure(ip, mask, gateway)`，默认值为 `10.0.2.15/24`、`gw 10.0.2.2`。
- **验收**　宿主机测试覆盖短帧（< 14 字节）、超长帧（> 1514 字节）、无关单播 MAC、未知 EtherType。

#### 8.7 ARP 解析与缓存

- [x] 实现 `src/net/arp.c`：仅接受 Ethernet/IPv4（`htype=1, ptype=0x0800, hlen=6, plen=4`）；应答针对本机 IP 的 ARP Request；学习收到的 ARP Reply 及合法 Request 的源映射；按固定容量与超时时间维护缓存。
- [x] 提供下一跳解析接口：同子网直接解析目标 IP，跨子网解析网关 IP；未命中时发起 ARP Request 并有界重试。
- **验收**　宿主机测试覆盖缓存命中/未命中/过期/驱逐、非本机请求忽略、畸形长度拒绝、广播 MAC 与零 IP 过滤。

#### 8.8 IPv4 收发与校验

- [x] 实现 `src/net/ipv4.c`：RX 校验版本、`IHL`、总长度、帧剩余长度、头部校验和、目的地址（本机或受限广播）；丢弃分片包（`MF` 或 `offset != 0`）；按协议号分发 `ICMP (1)` 与 `UDP (17)`。
- [x] TX 构造 `IHL=5`、`TTL=64` 的 IPv4 头并计算校验和，经 ARP + Ethernet 发送。
- **验收**　宿主机测试覆盖错误版本、`IHL < 5`、`IHL*4 > total_len`、`total_len > frame_len`、错误校验和、带选项合法包（跳过或明确拒绝策略一致）、分片丢弃、同网段与经网关路由。

#### 8.9 ICMP 与 UDP 协议核心

- [x] **ICMP**（`src/net/icmp.c`）：响应发往本机单播地址的 Echo Request（保持 id/seq/payload，重算校验和）；支持主动发送 Echo Request 并将匹配的 Echo Reply 放入对应等待槽（记录 RTT 与 TTL）；忽略发往广播地址的 Echo Request。
- [x] **UDP**（`src/net/udp.c`）：实现固定端点表（如 8～16 槽）、端口冲突检查与临时端口分配；RX 校验 `length >= 8`、与 IPv4 负载长度一致性及校验和（兼容 IPv4 中校验和为 0）；每端点维护有界接收队列，满时丢弃并计数；TX 计算校验和并将 `0x0000` 编码为 `0xFFFF`。
- **验收**　宿主机模拟对端完整覆盖：ICMP Echo 双向往返、错误类型/校验和/广播拒绝；UDP 0 字节与最大负载（1472 字节）收发、校验和为 0 的 RX 包、TX 校验和为 0 改写为 `0xFFFF`、端口未绑定、队列满丢包、端口复用与关闭释放。

### C. 内核调度、描述符与系统调用

#### 8.10 将轮询与唤醒接入任务调度器

- [x] 在 [task.c](../../src/task.c) 中增加 `TASK_NET` 等待状态与等待队列（支持可选绝对超时 `wakeup`）。
- [x] 网卡就绪时在主循环调用 `net_poll()`；当存在运行态网卡或 `TASK_NET` 任务时，将轮询周期合并入定时器 `wakeup`，避免空闲 `wfi` 错过收包。
- **验收**　阻塞在 `recvfrom` 上的任务不影响其他任务计算、睡眠和终端输入；带超时的等待能按时返回 `-EAGAIN`；无任务等待时仍能应答外部 ARP/ICMP 请求。

#### 8.11 为 fd 表增加 SOCKET 类型

- [ ] 扩展 [fd.h](../../src/fd.h) 中的 `enum file_kind`（增加 `SOCKET`）与关闭回调/句柄索引，确保 `fd_close()`、`fd_close_all()`、`fd_inherit()` 正确管理引用计数，最后一个引用关闭时释放对应 UDP/ICMP 端点及排队缓冲。
- **验收**　宿主机扩展 `tests/fd.sh`：验证 `fork` 共享 socket、`exec` 保留 socket、重复关闭、父子各自关闭与表满回收，`fd_pool_empty()` 在退出时仍为真。

#### 8.12 实现 socket / bind / sendto / recvfrom / setsockopt

- [ ] 在 [syscall_ids.h](../../src/syscall_ids.h)、[syscall_abi.h](../../src/syscall_abi.h) 与 [trap.c](../../src/arch/riscv/trap.c) 中按 Linux RV64 ABI 注册：
  - `USER_SYS_SOCKET = 198`
  - `USER_SYS_BIND = 200`
  - `USER_SYS_SENDTO = 206`
  - `USER_SYS_RECVFROM = 207`
  - `USER_SYS_SETSOCKOPT = 208`（仅 `SO_RCVTIMEO`）
- [ ] 所有用户指针参数（缓冲区、`sockaddr_in`、`socklen_t`、`timeval`）统一走 [user_memory.h](../../src/user_memory.h) 校验和复制，长度溢出或非法地址返回 `-EFAULT`，不支持的地址族/类型/标志返回对应 `-EAFNOSUPPORT` / `-EINVAL` / `-ENOSYS`。
- **验收**　覆盖非法 fd、对非 socket 调用 socket syscall、只读用户缓冲区作为 `recvfrom` 输出、跨页数据报复制、未绑定的 `sendto` 自动分配临时端口、端口已被占用返回 `-EADDRINUSE`、`MSG_DONTWAIT` 无数据时立即返回 `-EAGAIN`。

#### 8.13 核对资源边界与无网卡降级

- [ ] 在无网卡环境中调用 `socket()` 时返回明确错误（如 `-ENODEV` 或 `-ENETDOWN`），不崩溃、不泄漏 fd。
- [ ] 核对内核栈占用（大帧缓冲区均放在静态池或堆中，不放任务 4 KiB 内核栈）。
- **验收**　在 128 MiB 与 256 MiB 内存配置下检查页池余量、栈边界与无网卡回退行为。

### D. 用户态工具与端到端回归

#### 8.14 用户库 socket 封装

- [ ] 在 [usr/syscall.h](../../usr/syscall.h) / [usr/syscall.c](../../usr/syscall.c) 中增加 `user_socket`、`user_bind`、`user_sendto`、`user_recvfrom`、`user_setsockopt` 及 `struct user_sockaddr_in`、`htons`/`htonl`/`ntohs`/`ntohl` 等最小辅助。
- **验收**　对齐 [Linux RV64 ABI](../knowledge/15-linux-syscall-abi.md) 错误码约定：失败返回 `-1` 并设置 `user_errno`。

#### 8.15 新增磁盘验证程序与交互开关

- [ ] 新增零参数磁盘程序（控制 strip 后体积 < 32 KiB）：
  - `ping`：向默认网关 `10.0.2.2` 发送若干个 ICMP Echo Request，校验 Reply 的 id/seq/payload 并打印 RTT 或超时。
  - `udp_echo` / `udp_probe`：向指定测试地址与端口发送 UDP 数据报并校验回包（支持从标准输入读取简化目标或使用测试默认端口）。
- [ ] 在 [shell.sh](../../shell.sh) / [run.sh](../../run.sh) 中增加可选 `--net` 参数（默认保持无网卡或明确提示），记录用法到 `doc/knowledge/` 新文章（建议 `16-virtio-net-and-udp.md`）。
- **验收**　从 Shell 执行 `ping` 与 UDP 程序后能正常返回 `ucore> ` 提示符，输入 `exit` 后正常复位网卡并关机。

#### 8.16 端到端自动化回归

- [ ] 完成 `tests/net.sh`：
  1. 无网卡启动确认 `VirtIO net device absent` 且不崩溃。
  2. QEMU 对接 Python 帧对端验证：外部 ARP Request 应答、外部 ICMP Echo Request 应答（含 payload 核对与广播忽略）、UCore 主动 ICMP Echo Request/Reply、UDP 双向收发（含 0 字节、跨页、大包、校验和异常与 IP 分片丢弃）、接收超时返回 `-EAGAIN`。
  3. 验证任务异常退出、`fork` 后关闭、`close` 后再次绑定同端口、关机复位和页池页数完全恢复。
- [ ] （可选）在 `-netdev user,hostfwd=udp::...` 下执行宿主机 UDP 互操作检查（标记为环境允许时运行，不阻塞离线测试）。
- [ ] 补跑全部现有回归测试，确认零回退。

## 明确暂不包含（后续范围）

以下能力不在本次计划范围内，避免首版复杂度失控：

- TCP 状态机与流式套接字（`connect`/`listen`/`accept`/`shutdown`）
- DHCP 自动配置与 DNS 解析
- IPv6、IP 分片与重组、多网口路由表、回环接口 `127.0.0.1` 特殊路径
- PLIC 外部中断驱动的 VirtIO 收发（当前先沿用轮询 + 定时唤醒）
- 零拷贝 DMA / mbuf 链、多核并发锁、`poll`/`select`/`epoll`
- 原始套接字（`SOCK_RAW`）、通用 `ioctl`、Shell 命令行参数解析（`argv`）

## 回归验证清单

实现过程中，除逐项运行新增的宿主机与 QEMU 网络测试（拟新增 `tests/net_proto.sh`、`tests/net.sh`）外，须保持既有回归全绿：

```bash
./tests/fdt.sh
./tests/virtio_mmio.sh
./tests/ucfs.sh
./tests/user_apps.sh
./tests/user_memory.sh
./tests/sv39.sh
./tests/kmalloc.sh
./build.sh
./tests/boot.sh
./tests/boot.sh 256
./tests/user_faults.sh
./tests/user_write.sh
./tests/syscall_abi.sh
./tests/user_brk.sh
./tests/user_malloc.sh
./tests/user_sleep.sh
./tests/user_process.sh
./tests/storage.sh
./tests/storage_persist.sh
./tests/shell.sh
./tests/disk_exec.sh
./tests/image.sh
./tests/input.sh
./tests/files.sh
./tests/fd.sh
./tests/serial.sh
```
