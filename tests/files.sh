#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
source ./env.sh
./build.sh build/files.elf
work=$(mktemp -d build/files.XXXXXXXX)
cc -std=c11 -Wall -Wextra -O2 tools/mkfs.c -o "$work/mkfs"
"$work/mkfs" "$work/disk.raw" 2048
PYTHONPATH=tests python3 -B - "$work" <<'PY'
from pathlib import Path
from serial_session import qemu
import sys
import struct

work = Path(sys.argv[1])
image = work / "disk.raw"
raw = bytearray(image.read_bytes())
struct.pack_into("<II", raw, 28, 2042, 63)
raw[4096] = 63
struct.pack_into("<IIII", raw, 8192, 1, 4100, 4, 5)
struct.pack_into("<I32s", raw, 12288, 1, b"sample")
raw[16384:16384 + 4100] = bytes(i % 256 for i in range(4100))
image.write_bytes(raw)
with qemu("build/files.elf", work / "files.log", work / "disk.raw") as guest:
    guest.expect(b"U-mode files exited with status 0")
    guest.shutdown()
PY
