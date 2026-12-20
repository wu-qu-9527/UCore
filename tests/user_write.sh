#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
source ./env.sh
./build.sh build/tests/write.elf
log=build/tests/write.log
timeout 15 "${QEMU:-qemu-system-riscv64}" -machine virt -bios "$UCORE_BIOS" -smp 1 -m 128 \
    -display none -serial stdio -monitor none -kernel build/tests/write.elf > "$log"
python3 - "$log" <<'PY'
import sys
from pathlib import Path

lines = Path(sys.argv[1]).read_bytes().replace(b"\r", b"").splitlines()
start = next(i for i, line in enumerate(lines) if line.startswith(b"Loaded user ELF: test_b "))
expected = [b"W\0" + b"x" * 130, b"P", b"ok", b"err"] * 2
expected += [b"U-mode test_a exited with status 0", b"U-mode test_b exited with status 0"]
if lines[-1] != b"Shutdown." or sorted(lines[start+1:-1]) != sorted(expected):
    sys.exit(f"Unexpected write output: {lines[start+1:]!r}")
print("User write passed: binary output, page boundaries, short writes and invalid buffers.")
PY
