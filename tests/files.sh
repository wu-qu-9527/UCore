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

work = Path(sys.argv[1])
with qemu("build/files.elf", work / "files.log", work / "disk.raw") as guest:
    guest.expect(b"U-mode files exited with status 0")
    guest.shutdown()
PY
