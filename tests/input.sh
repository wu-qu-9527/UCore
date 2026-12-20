#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
source ./env.sh
./build.sh build/tests/input.elf
PYTHONPATH=tests python3 -B - <<'PY'
from serial_session import qemu
with qemu("build/tests/input.elf", "build/tests/input.log") as guest:
    guest.expect(b"Input ready")
    guest.send(b"A\0")
    guest.expect(b"Received 65 0")
    guest.shutdown()
PY
