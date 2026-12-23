#!/usr/bin/env python3
"""Host-side frame peer for QEMU -netdev stream (4-byte big-endian length prefix)."""

import os
import select
import socket
import struct
import subprocess
import tempfile
import time


DEFAULT_MAC = "52:54:00:12:34:56"


def recv_exact(conn, count, deadline):
    chunks = []
    remaining = count
    while remaining > 0:
        timeout = deadline - time.monotonic()
        if timeout <= 0:
            raise TimeoutError("timed out waiting for frame bytes")
        readable, _, _ = select.select([conn], [], [], timeout)
        if not readable:
            raise TimeoutError("timed out waiting for frame bytes")
        data = conn.recv(remaining)
        if not data:
            raise EOFError("QEMU stream netdev closed")
        chunks.append(data)
        remaining -= len(data)
    return b"".join(chunks)


class FramePeer:
    """Binds a Unix domain stream socket for QEMU virtio-net-device."""

    def __init__(self, sock_dir=None, timeout=15.0):
        self._tmpdir = None
        if sock_dir is None:
            self._tmpdir = tempfile.TemporaryDirectory(prefix="ucore-net-")
            sock_dir = self._tmpdir.name
        self.sock_path = os.path.join(sock_dir, "net.sock")
        self.timeout = timeout
        self._server = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        self._server.bind(self.sock_path)
        self._server.listen(1)
        self._server.settimeout(timeout)
        self._conn = None

    def netdev_args(self, net_id="net0", bus="virtio-mmio-bus.1", mac=DEFAULT_MAC):
        return [
            "-global", "virtio-mmio.force-legacy=false",
            "-netdev", f"stream,id={net_id},addr.type=unix,addr.path={self.sock_path}",
            "-device", f"virtio-net-device,netdev={net_id},bus={bus},mac={mac}",
        ]

    def accept(self, timeout=None):
        self._server.settimeout(self.timeout if timeout is None else timeout)
        conn, _ = self._server.accept()
        conn.setblocking(False)
        self._conn = conn

    def send_frame(self, frame):
        if self._conn is None:
            raise RuntimeError("peer connection is not accepted")
        if len(frame) < 14 or len(frame) > 1514:
            raise ValueError(f"invalid Ethernet frame length: {len(frame)}")
        packet = struct.pack(">I", len(frame)) + frame
        self._conn.setblocking(True)
        try:
            self._conn.sendall(packet)
        finally:
            self._conn.setblocking(False)

    def recv_frame(self, timeout=5.0):
        if self._conn is None:
            raise RuntimeError("peer connection is not accepted")
        deadline = time.monotonic() + timeout
        header = recv_exact(self._conn, 4, deadline)
        (length,) = struct.unpack(">I", header)
        if length > 65536:
            raise ValueError(f"invalid stream frame length: {length}")
        return recv_exact(self._conn, length, deadline)

    def close(self):
        if self._conn is not None:
            self._conn.close()
            self._conn = None
        self._server.close()
        if os.path.exists(self.sock_path):
            os.unlink(self.sock_path)
        if self._tmpdir is not None:
            self._tmpdir.cleanup()
            self._tmpdir = None

    def __enter__(self):
        return self

    def __exit__(self, exc_type, exc, tb):
        self.close()


def run_qemu_with_peer(qemu, bios, kernel, extra_args=(), timeout=15.0,
                       sock_dir=None, mac=DEFAULT_MAC, handler=None):
    with FramePeer(sock_dir=sock_dir, timeout=timeout) as peer:
        cmd = [
            qemu, "-machine", "virt", "-bios", bios, "-smp", "1", "-m", "128",
            "-display", "none", "-serial", "stdio", "-monitor", "none",
            "-kernel", str(kernel),
            *peer.netdev_args(mac=mac),
            *extra_args,
        ]
        proc = subprocess.Popen(
            cmd,
            stdin=subprocess.DEVNULL,
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
        )
        try:
            peer.accept(timeout=timeout)
            if handler is not None:
                handler(peer, proc)
            stdout, stderr = proc.communicate(timeout=timeout)
        except Exception:
            proc.kill()
            proc.wait(timeout=5)
            raise
        return proc.returncode, stdout, stderr


def main():
    import argparse
    import sys

    parser = argparse.ArgumentParser(description="Run QEMU with a stream VirtIO-Net peer")
    parser.add_argument("--qemu", required=True)
    parser.add_argument("--bios", required=True)
    parser.add_argument("--kernel", required=True)
    parser.add_argument("--sock-dir")
    parser.add_argument("--log")
    parser.add_argument("--timeout", type=float, default=15.0)
    parser.add_argument("--mac", default=DEFAULT_MAC)
    parser.add_argument("--qemu-args", nargs=argparse.REMAINDER, default=[])
    args = parser.parse_args()

    rc, stdout, stderr = run_qemu_with_peer(
        args.qemu, args.bios, args.kernel,
        extra_args=args.qemu_args, timeout=args.timeout,
        sock_dir=args.sock_dir, mac=args.mac,
    )
    if args.log:
        with open(args.log, "wb") as f:
            f.write(stdout)
    if stderr:
        sys.stderr.buffer.write(stderr)
    sys.stdout.buffer.write(stdout)
    return rc


if __name__ == "__main__":
    raise SystemExit(main())
