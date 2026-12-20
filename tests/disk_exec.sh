#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
source ./env.sh
./build.sh build/disk_exec.elf build/disk/check
work=$(mktemp -d build/exec.XXXXXXXX)
cc -std=c11 -Wall -Wextra -O2 tools/mkfs.c -o "$work/mkfs"
printf 'abc' > "$work/text"
head -c 100 build/disk/check > "$work/bad"
python3 tools/image.py --mkfs "$work/mkfs" "$work/disk.raw" \
    check=build/disk/check text="$work/text" bad="$work/bad"
PYTHONPATH=tests python3 -B - "$work" <<'PY'
from pathlib import Path
from serial_session import qemu
import sys

work = Path(sys.argv[1])
with qemu("build/disk_exec.elf", work / "guest.log", work / "disk.raw", True) as guest:
    guest.expect(b"disk exec ok")
    guest.expect(b"U-mode check exited with status 0")
    guest.shutdown()
PY
