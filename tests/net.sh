#!/usr/bin/env bash
set -euo pipefail

CDPATH= cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.."
source ./env.sh
qemu=${QEMU:-qemu-system-riscv64}
./build.sh
mkdir -p build/tests
work=$(mktemp -d build/tests/net.XXXXXXXX)
echo "Net test directory: $work"

# Create a sparse 8 MiB raw image to verify virtio-blk (bus 0) + virtio-net (bus 1) coexist.
image="$work/disk.raw"
python3 - "$image" <<'PY'
from pathlib import Path
import sys

with Path(sys.argv[1]).open("xb") as disk:
    disk.truncate(8 * 1024 * 1024)
PY

disk_args=(
    -global virtio-mmio.force-legacy=false
    -drive "if=none,id=disk0,format=raw,file=$image"
    -device virtio-blk-device,drive=disk0,bus=virtio-mmio-bus.0
)

# Dump DTB with both devices attached. Decompile with dtc when available.
# Use hubport so dumpdtb does not need a live peer socket.
timeout 15 "$qemu" -machine "virt,dumpdtb=$work/virt.dtb" \
    -bios "$UCORE_BIOS" -smp 1 -m 128 -display none -monitor none -serial none \
    -kernel build/kernel.elf "${disk_args[@]}" \
    -netdev hubport,id=net0,hubid=0 \
    -device virtio-net-device,netdev=net0,bus=virtio-mmio-bus.1,mac=52:54:00:12:34:56
if command -v dtc >/dev/null; then
    dtc -q -I dtb -O dts -o "$work/virt.dts" "$work/virt.dtb"
    awk '
        /\{$/ { node = $1; reg = ""; compatible = "" }
        $1 == "reg" { reg = $0; sub(/^[[:space:]]+/, "", reg) }
        $1 == "compatible" && /"virtio,mmio"/ { compatible = $3 }
        $1 == "};" && compatible {
            if (!reg) exit 1
            print node, "compatible =", compatible, reg
            compatible = ""
            count++
        }
        END { if (!count) exit 1 }
    ' "$work/virt.dts" | tee "$work/virtio-mmio.txt"
else
    echo "dtc not found; kept binary DTB at $work/virt.dtb"
fi

echo "Boot without NIC"
./tests/boot.sh --qemu-args -global virtio-mmio.force-legacy=false

echo "Boot with VirtIO block (bus 0) and VirtIO net (bus 1) via stream peer"
python3 tests/net_peer.py --qemu "$qemu" --bios "$UCORE_BIOS" --kernel build/kernel.elf \
    --sock-dir "$work" --log "$work/net-boot.log" \
    --qemu-args -drive "if=none,id=disk0,format=raw,file=$image" \
    -device virtio-blk-device,drive=disk0,bus=virtio-mmio-bus.0 \
    >/dev/null
tr -d '\r' < "$work/net-boot.log" > "$work/net-boot.lf.log"
grep -q "^VirtIO MMIO windows=" "$work/net-boot.lf.log"
grep -Eq "^VirtIO net device pa=0x10002000 va=0x[0-9a-f]+$" "$work/net-boot.lf.log"
grep -Eq "^VirtIO net mac=52:54:00:12:34:56 link=[01]$" "$work/net-boot.lf.log"
grep -q "^VirtIO net queues ready$" "$work/net-boot.lf.log"
grep -q "^Shutdown\.$" "$work/net-boot.lf.log"

echo "Raw Ethernet frame TX/RX round-trip (12 frames, > queue size)"
./build.sh build/tests/net_raw.elf
python3 - "$qemu" "$UCORE_BIOS" "$work" <<'PY'
import sys
from pathlib import Path
sys.path.insert(0, "tests")
import net_peer

qemu, bios, work = sys.argv[1:4]

def echo_handler(peer, proc):
    for expected_seq in range(12):
        frame = peer.recv_frame(timeout=5.0)
        assert len(frame) == 64, f"unexpected frame length {len(frame)}"
        assert frame[12:14] == b"\x88\xb5", frame[12:14]
        assert frame[14] == expected_seq, (frame[14], expected_seq)
        assert frame[15] == (0xa0 ^ expected_seq)
        reply = bytearray(frame)
        reply[0:6] = frame[6:12]
        reply[6:12] = frame[0:6]
        reply[15] = 0x55 ^ expected_seq
        peer.send_frame(bytes(reply))

rc, out, err = net_peer.run_qemu_with_peer(qemu, bios, "build/tests/net_raw.elf", sock_dir=work, handler=echo_handler)
Path(work, "net-raw.log").write_bytes(out)
assert rc == 0, f"QEMU exited with {rc}: {err.decode(errors='replace')}"
text = out.decode(errors="replace").replace("\r", "")
assert "Net raw probe passed\n" in text, text
assert "Shutdown.\n" in text, text
PY

echo "End-to-end Shell + ARP + ICMP + UDP test"
./build.sh build/shell.elf build/disk/ping build/disk/udp_echo
cc -std=c11 -Wall -Wextra -O2 tools/mkfs.c -o "$work/mkfs"
python3 tools/image.py --mkfs "$work/mkfs" "$work/net-shell.raw" \
    ping=build/disk/ping udp_echo=build/disk/udp_echo
python3 tests/net_e2e.py "$qemu" "$UCORE_BIOS" build/shell.elf "$work/net-shell.raw" "$work"
echo "Net environment passed: DTB dumped, disk+NIC coexist, raw frame wraparound, ARP/ICMP/UDP E2E, clean shutdown."
