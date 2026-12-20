#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
source ./env.sh
./build.sh build/shell.elf
PYTHONPATH=tests python3 -B - <<'PY'
from serial_session import qemu

with qemu("build/shell.elf", "build/shell-nodisk.log") as guest:
    boot = guest.expect(b"ucore> ")
    assert b"VirtIO block device absent" in boot and boot.count(b"Loaded user ELF:") == 1
    guest.send(b"exit\r")
    assert b"ucore> " not in guest.expect(b"U-mode shell exited with status 0")
    guest.shutdown()
PY
