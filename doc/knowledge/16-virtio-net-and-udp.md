# VirtIO-Net、ICMP 与 UDP

UCore 第八阶段在现代 VirtIO-MMIO 上实现最小网络栈，并通过 Linux RV64 socket 系统调用向用户态开放 ICMP Echo 与 UDP 数据报通信。

## 设备初始化与收发模型

- 块设备使用 `virtio-mmio-bus.0`（`0x10001000`），网卡使用 `virtio-mmio-bus.1`（`0x10002000`），共享 [virtio_mmio.c](../../src/virtio_mmio.c) 中的窗口校验、复位、特性读写与队列地址写入。
- [virtio_net.c](../../src/virtio_net.c) 探测 `DeviceID = 1` 与版本 `2`，协商 `VIRTIO_F_VERSION_1`、`VIRTIO_NET_F_MAC` 及可选 `VIRTIO_NET_F_STATUS`。启用 `VIRTIO_F_VERSION_1` 后，`virtio_net_hdr` 固定为 **12 字节**。
- 使用 queue 0（receiveq）和 queue 1（transmitq），各 8 个描述符。每条缓冲占一个 4 KiB 页，所有 DMA 页仅在确认设备复位成功后才归还页池；复位超时时保留隔离。
- 内核尚未引入 PLIC，收包由 [task.c](../../src/task.c) 主循环的 `poll_net()` 以 10 ms 周期合并进定时唤醒。

## 协议栈与默认配置

协议实现位于 `src/net/`，通过 `struct net_device`（[net_dev.h](../../src/net_dev.h)）与 MMIO 硬件解耦，可在宿主机直接单元测试：

- 默认静态配置：`10.0.2.15/24`，网关 `10.0.2.2`（[config.h](../../src/net/config.h)）。
- 支持 Ethernet II、ARP 缓存与下一跳解析（含最多 4 个 ARP 待发缓存包）、IPv4 校验（丢弃分片包）、ICMP Echo 双向收发（忽略广播 Echo Request）以及 UDP 固定端点表（兼容 RX 校验和 `0`，TX 校验和 `0x0000` 编码为 `0xFFFF`）。

## 系统调用与示例程序

| 调用与编号 | UCore 行为 |
| --- | --- |
| `socket` 198 | 仅支持 `AF_INET`、`SOCK_DGRAM`、`0`/`IPPROTO_UDP (17)`/`IPPROTO_ICMP (1)`；无网卡返回 `-ENETDOWN` |
| `bind` 200 | 绑定 UDP 本地 IPv4 地址和端口（0 表示分配临时端口 `49152`～`65535`），冲突返回 `-EADDRINUSE` |
| `sendto` 206 | 向指定 `sockaddr_in` 发送 UDP 或 ICMP Echo 数据报，支持 `MSG_DONTWAIT` |
| `recvfrom` 207 | 阻塞或按 `MSG_DONTWAIT` / `SO_RCVTIMEO` 接收数据报，超时返回 `-EAGAIN` |
| `setsockopt` 208 | 仅支持 `SOL_SOCKET` + `SO_RCVTIMEO` |

`SOCKET` 描述符复用 [fd.c](../../src/fd.c) 的引用计数与 `on_close` 回调，`fork`、`exec`、`close` 与异常退出自动回收端点资源。

示例磁盘程序：

- `ping`（[usr/ping.c](../../usr/ping.c)）：向 `10.0.2.2` 发送 3 个 ICMP Echo Request 并校验回复。
- `udp_echo`（[usr/udp_echo.c](../../usr/udp_echo.c)）：绑定本地 UDP 5000 端口，向 `10.0.2.2:5000` 发送 `ucore-udp-ping` 并打印回包。

## 运行与测试

- 运行宿主机协议栈测试：`./tests/net_proto.sh`、`./tests/virtio_net.sh`
- 运行 QEMU 端到端网络测试（通过 `-netdev stream` 连接 Python 帧对端，无需 root 或 slirp）：`./tests/net.sh`
- 启动带网卡的 Shell：`./run.sh --net`（如设置 `UCORE_NET_SOCK=/path/to.sock` 则接入 stream 对端；若 QEMU 编译了 `user` 后端则自动启用 slirp）
