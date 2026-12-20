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
with qemu("build/disk_exec.elf", work / "guest.log", work / "disk.raw", True, memory=16) as guest:
    guest.expect(b"exec rollback ok", timeout=20)
    guest.expect(b"disk exec ok")
    guest.expect(b"U-mode check exited with status 0")
    guest.shutdown()
PY
./build.sh build/disk_process.elf build/disk/hello build/disk/status build/disk/fault
PYTHONPATH=tests python3 -B - "$work" <<'PY'
from pathlib import Path
from serial_session import qemu
import subprocess
import sys

work = Path(sys.argv[1])
for version in ("UCFS", "disk"):
    exe = Path("build/disk/hello").read_bytes().replace(b"Hello from UCFS!", f"Hello from {version}!".encode())
    (work / "hello").write_bytes(exe)
    image = work / f"process-{version}.raw"
    subprocess.run([sys.executable, "tools/image.py", "--mkfs", work / "mkfs", image,
                    f"hello={work}/hello", "status=build/disk/status", "fault=build/disk/fault"], check=True)
    with qemu("build/disk_process.elf", work / f"{version}.log", image, True) as guest:
        log = guest.expect(b"U-mode disk_process exited with status 0")
        assert log.count(f"Hello from {version}!".encode()) == 13
        assert b"exec failed" in log and b"User exception" in log
        guest.shutdown()
PY
