#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
source ./env.sh
./build.sh build/syscall_abi.elf
work=$(mktemp -d build/abi.XXXXXXXX)
cc -std=c11 -Wall -Wextra -O2 tools/mkfs.c -o "$work/mkfs"
"$work/mkfs" "$work/disk.raw" 64
PYTHONPATH=tests python3 -B - "$work" <<'PY'
from pathlib import Path
from serial_session import qemu
import sys

work = Path(sys.argv[1])
with qemu("build/syscall_abi.elf", work / "abi.log", work / "disk.raw") as guest:
    guest.expect(b"U-mode syscall_abi exited with status 42")
    guest.expect(b"U-mode syscall_abi exited with status 0")
    guest.shutdown()
PY
echo "RV64 syscall ABI passed."
