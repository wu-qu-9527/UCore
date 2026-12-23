#!/usr/bin/env python3
"""End-to-end QEMU test: ARP, ICMP (both directions), UDP, broadcast/fragment drops, Shell recovery."""

import os
from pathlib import Path
import select
import socket
import struct
import subprocess
import sys
import threading
import time

sys.path.insert(0, str(Path(__file__).parent))
import net_peer

GUEST_MAC = bytes.fromhex("525400123456")
PEER_MAC = bytes.fromhex("525400aabbcc")
GUEST_IP = bytes([10, 0, 2, 15])
PEER_IP = bytes([10, 0, 2, 2])
BCAST_MAC = b"\xff" * 6
BCAST_IP = b"\xff" * 4


def inet_checksum(data):
    if len(data) % 2:
        data += b"\x00"
    total = sum(struct.unpack(f">{len(data)//2}H", data))
    while total >> 16:
        total = (total & 0xffff) + (total >> 16)
    return (~total) & 0xffff


def udp_checksum(src_ip, dst_ip, udp_pkt):
    pseudo = src_ip + dst_ip + struct.pack(">BBH", 0, 17, len(udp_pkt))
    return inet_checksum(pseudo + udp_pkt)


def build_arp(oper, sha, spa, tha, tpa):
    return (struct.pack(">HHBBH", 1, 0x0800, 6, 4, oper) + sha + spa + tha + tpa)


def build_ipv4(src_ip, dst_ip, proto, payload, flags_frag=0):
    hdr = struct.pack(">BBHHHBBH4s4s",
                      0x45, 0, 20 + len(payload), 1, flags_frag,
                      64, proto, 0, src_ip, dst_ip)
    csum = inet_checksum(hdr)
    hdr = hdr[:10] + struct.pack(">H", csum) + hdr[12:]
    return hdr + payload


def build_eth(dst, src, ethertype, payload):
    return dst + src + struct.pack(">H", ethertype) + payload


class SerialGuest:
    def __init__(self, proc, log_path):
        self.proc = proc
        self.log = open(log_path, "wb")
        self.buf = bytearray()

    def expect(self, marker, timeout=10.0):
        deadline = time.monotonic() + timeout
        while True:
            idx = self.buf.find(marker)
            if idx != -1:
                end = idx + len(marker)
                out = bytes(self.buf[:end])
                del self.buf[:end]
                return out
            left = deadline - time.monotonic()
            if left <= 0:
                raise TimeoutError(f"timed out waiting for {marker!r}; buffered={bytes(self.buf)!r}")
            readable, _, _ = select.select([self.proc.stdout], [], [], left)
            if not readable:
                continue
            chunk = os.read(self.proc.stdout.fileno(), 4096)
            if not chunk:
                raise EOFError(f"serial closed waiting for {marker!r}; buffered={bytes(self.buf)!r}")
            self.log.write(chunk)
            self.log.flush()
            self.buf.extend(chunk)

    def send(self, data):
        self.proc.stdin.write(data)
        self.proc.stdin.flush()

    def close(self):
        self.log.close()


def run_e2e(qemu, bios, kernel, disk_image, work_dir):
    stats = {
        "arp_reply_to_peer": 0,
        "icmp_echo_reply_to_peer": 0,
        "icmp_echo_from_guest": 0,
        "udp_from_guest": 0,
        "unexpected_broadcast_reply": 0,
    }
    stop_evt = threading.Event()
    errors = []

    def peer_loop(peer):
        try:
            while not stop_evt.is_set():
                try:
                    frame = peer.recv_frame(timeout=0.1)
                except TimeoutError:
                    continue
                except EOFError:
                    break
                if len(frame) < 14:
                    continue
                ethertype = struct.unpack(">H", frame[12:14])[0]
                payload = frame[14:]
                if ethertype == 0x0806 and len(payload) >= 28:
                    oper = struct.unpack(">H", payload[6:8])[0]
                    sha, spa, _, tpa = payload[8:14], payload[14:18], payload[18:24], payload[24:28]
                    if oper == 1 and tpa == PEER_IP:
                        reply = build_arp(2, PEER_MAC, PEER_IP, sha, spa)
                        peer.send_frame(build_eth(sha, PEER_MAC, 0x0806, reply))
                    elif oper == 2 and spa == GUEST_IP and tpa == PEER_IP:
                        assert sha == GUEST_MAC, sha
                        stats["arp_reply_to_peer"] += 1
                elif ethertype == 0x0800 and len(payload) >= 20:
                    ihl = (payload[0] & 0x0f) * 4
                    total_len = struct.unpack(">H", payload[2:4])[0]
                    proto = payload[9]
                    src_ip = payload[12:16]
                    dst_ip = payload[16:20]
                    l4 = payload[ihl:total_len]
                    if proto == 1 and len(l4) >= 8:
                        assert inet_checksum(l4) == 0, "bad ICMP checksum from guest"
                        icmp_type = l4[0]
                        if icmp_type == 0:
                            ident, seq = struct.unpack(">HH", l4[4:8])
                            if ident == 0xbeef:
                                stats["unexpected_broadcast_reply"] += 1
                            elif ident == 0x4321 and seq == 7 and l4[8:] == b"host-ping":
                                stats["icmp_echo_reply_to_peer"] += 1
                        elif icmp_type == 8 and dst_ip == PEER_IP:
                            assert l4[8:] == b"ucore-ok", l4[8:]
                            stats["icmp_echo_from_guest"] += 1
                            rep = bytearray(l4)
                            rep[0] = 0
                            rep[2:4] = b"\x00\x00"
                            rep[2:4] = struct.pack(">H", inet_checksum(bytes(rep)))
                            ip = build_ipv4(PEER_IP, src_ip, 1, bytes(rep))
                            peer.send_frame(build_eth(GUEST_MAC, PEER_MAC, 0x0800, ip))
                    elif proto == 17 and len(l4) >= 8:
                        sport, dport, ulen, csum = struct.unpack(">HHHH", l4[:8])
                        assert csum != 0 and udp_checksum(src_ip, dst_ip, l4[:ulen]) == 0, "bad UDP checksum"
                        data = l4[8:ulen]
                        if dport == 5000 and data == b"ucore-udp-ping":
                            stats["udp_from_guest"] += 1
                            body = b"pong-from-host"
                            hdr = struct.pack(">HHHH", dport, sport, 8 + len(body), 0)
                            cs = udp_checksum(PEER_IP, src_ip, hdr + body)
                            udp_rep = hdr[:6] + struct.pack(">H", cs if cs else 0xffff) + body
                            ip = build_ipv4(PEER_IP, src_ip, 17, udp_rep)
                            peer.send_frame(build_eth(GUEST_MAC, PEER_MAC, 0x0800, ip))
        except Exception as exc:
            errors.append(exc)

    with net_peer.FramePeer(sock_dir=str(work_dir), timeout=15.0) as peer:
        cmd = [
            qemu, "-machine", "virt", "-bios", bios, "-smp", "1", "-m", "128",
            "-display", "none", "-serial", "stdio", "-monitor", "none",
            "-kernel", str(kernel),
            "-drive", f"if=none,id=disk0,format=raw,file={disk_image}",
            "-device", "virtio-blk-device,drive=disk0,bus=virtio-mmio-bus.0",
            *peer.netdev_args(),
        ]
        proc = subprocess.Popen(cmd, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        guest = SerialGuest(proc, Path(work_dir) / "net-e2e.log")
        try:
            peer.accept(timeout=15.0)
            t = threading.Thread(target=peer_loop, args=(peer,), daemon=True)
            t.start()

            boot = guest.expect(b"ucore> ", timeout=15.0)
            assert b"VirtIO net queues ready" in boot, boot

            # 1) Unsolicited ARP Request for guest IP while shell sits idle at prompt.
            peer.send_frame(build_eth(BCAST_MAC, PEER_MAC, 0x0806,
                                      build_arp(1, PEER_MAC, PEER_IP, b"\x00" * 6, GUEST_IP)))
            # 2) Unsolicited ICMP Echo Request to guest IP while idle.
            echo = struct.pack(">BBHHH", 8, 0, 0, 0x4321, 7) + b"host-ping"
            echo = echo[:2] + struct.pack(">H", inet_checksum(echo)) + echo[4:]
            peer.send_frame(build_eth(GUEST_MAC, PEER_MAC, 0x0800,
                                      build_ipv4(PEER_IP, GUEST_IP, 1, echo)))
            # 3) Broadcast ICMP Echo Request (must NOT be answered).
            bcast_echo = struct.pack(">BBHHH", 8, 0, 0, 0xbeef, 1) + b"bcast"
            bcast_echo = bcast_echo[:2] + struct.pack(">H", inet_checksum(bcast_echo)) + bcast_echo[4:]
            peer.send_frame(build_eth(BCAST_MAC, PEER_MAC, 0x0800,
                                      build_ipv4(PEER_IP, BCAST_IP, 1, bcast_echo)))
            # 4) Fragmented IPv4 packet (MF=1) must be silently dropped without crash.
            peer.send_frame(build_eth(GUEST_MAC, PEER_MAC, 0x0800,
                                      build_ipv4(PEER_IP, GUEST_IP, 1, echo, flags_frag=0x2000)))

            # Give the 10 ms polling loop plenty of room to respond while shell is idle.
            deadline = time.monotonic() + 2.0
            while (stats["arp_reply_to_peer"] < 1 or stats["icmp_echo_reply_to_peer"] < 1):
                if time.monotonic() > deadline:
                    raise AssertionError(f"idle ARP/ICMP reply timed out: {stats}")
                time.sleep(0.02)

            # 5) Run guest ping command.
            guest.send(b"ping\n")
            ping_out = guest.expect(b"ucore> ", timeout=15.0).replace(b"\r", b"")
            assert b"reply seq=1 bytes=16\n" in ping_out, ping_out
            assert b"reply seq=2 bytes=16\n" in ping_out, ping_out
            assert b"reply seq=3 bytes=16\n" in ping_out, ping_out
            assert b"U-mode ping exited with status 0\n" in ping_out, ping_out

            # 6) Run guest udp_echo command.
            guest.send(b"udp_echo\n")
            udp_out = guest.expect(b"ucore> ", timeout=15.0).replace(b"\r", b"")
            assert b"udp reply: pong-from-host\n" in udp_out, udp_out
            assert b"U-mode udp_echo exited with status 0\n" in udp_out, udp_out

            # 7) Clean shutdown (verifies virtio_net_stop + page_pool leak check).
            guest.send(b"exit\n")
            end_out = guest.expect(b"Shutdown.", timeout=15.0)
            assert b"U-mode shell exited with status 0" in end_out, end_out
            stop_evt.set()
            t.join(timeout=2.0)
            rc = proc.wait(timeout=10.0)
            assert rc == 0, f"QEMU exited with {rc}"
        except Exception:
            stop_evt.set()
            proc.kill()
            proc.wait(timeout=5)
            raise
        finally:
            guest.close()

    assert not errors, f"peer errors: {errors}"
    assert stats["unexpected_broadcast_reply"] == 0, stats
    assert stats["icmp_echo_from_guest"] == 3, stats
    assert stats["udp_from_guest"] == 1, stats
    print(f"E2E net passed: {stats}")


if __name__ == "__main__":
    run_e2e(sys.argv[1], sys.argv[2], sys.argv[3], sys.argv[4], sys.argv[5])
