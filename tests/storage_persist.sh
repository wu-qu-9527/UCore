#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
source ./env.sh
./build.sh build/kernel.elf build/tests/persist_write.elf build/tests/persist_read.elf
mkdir -p build/tests
work=$(mktemp -d build/tests/persist.XXXXXXXX)
echo "Persistence test directory: $work"
image="$work/ucfs.raw"
cc -std=c11 -Wall -Wextra -Werror -O2 tools/mkfs.c -o "$work/mkfs"
"$work/mkfs" "$image" 2048

boot_disk() {
    local phase=$1 readonly=$2 log="$work/$1.log"
    timeout 15 "${QEMU:-qemu-system-riscv64}" -machine virt -bios "$UCORE_BIOS" -smp 1 -m 128 \
        -display none -serial stdio -monitor none -kernel "build/tests/persist_$phase.elf" \
        -global virtio-mmio.force-legacy=false \
        -drive "if=none,id=disk0,format=raw,file=$image,readonly=$readonly" \
        -device virtio-blk-device,drive=disk0,bus=virtio-mmio-bus.0 > "$log"
    grep '^UCFS ' "$log"
    tr -d '\r' < "$log" | tail -3 | diff -u <(printf 'Storage probe passed\nVirtIO net device absent\nShutdown.\n') -
}

boot_disk write off
grep -q '^UCFS wrote persistence\.bin bytes=5073' "$work/write.log"
# 独立解析磁盘上的目录、inode 和数据，不依赖内核读路径。
python3 - "$image" <<'PY'
from pathlib import Path
import struct
import sys
raw = Path(sys.argv[1]).read_bytes()
number, name = struct.unpack_from("<I32s", raw, 3 * 4096)
assert name.rstrip(b"\0") == b"persistence.bin" and 1 <= number <= 64
used, length, a, b = struct.unpack_from("<4I", raw, 8192 + (number - 1) * 64)
assert used == 1 and length == 5073 and a != b and min(a, b) >= 4 and max(a, b) < 2048
content = raw[a*4096:(a+1)*4096] + raw[b*4096:(b+1)*4096]
assert content[:length] == bytes((i * 37 + i // 256) % 256 for i in range(length))
PY
sha256sum "$image" > "$work/before-read.sha256"
boot_disk read on
grep -q '^UCFS verified persistence\.bin bytes=5073' "$work/read.log"
sha256sum --check "$work/before-read.sha256"
./tests/boot.sh
echo "UCFS persistence passed across two QEMU boots."
