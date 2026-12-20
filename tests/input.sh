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
cc -std=c11 -Wall -Wextra -Werror tests/console.c src/console.c -o build/tests/console
build/tests/console
./build.sh build/stdin_probe.elf
PYTHONPATH=tests python3 -B - <<'PY'
from serial_session import qemu
with qemu("build/stdin_probe.elf", "build/tests/stdin.log") as guest:
    guest.expect(b"stdin ready")
    guest.send(b"ab")
    guest.expect(b"child ready")
    guest.expect(b"timer awake")
    guest.send(b"xy")
    guest.expect(b"readers ok")
    guest.expect(b"U-mode stdin_probe exited with status 0")
    guest.shutdown()
PY
./build.sh build/line_probe.elf
PYTHONPATH=tests python3 -B - <<'PY'
from serial_session import qemu
with qemu("build/line_probe.elf", "build/tests/line.log") as guest:
    guest.expect(b"line> ")
    guest.send(b"\r\n\x08abc")
    assert guest.expect(b"abc").replace(b"\r", b"") == b"\nabc"
    guest.send(b"\x08\x7fd\r\n12345678\ndone\n")
    result = guest.expect(b"U-mode line_probe exited with status 0").replace(b"\r", b"")
    assert result.startswith(b"\b \b\b \bd\n1234\ndone\n")
    guest.shutdown()
PY
