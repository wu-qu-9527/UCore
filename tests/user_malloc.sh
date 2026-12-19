#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
source ./env.sh
./build.sh build/tests/malloc.elf
log=build/tests/malloc.log
timeout 15 "${QEMU:-qemu-system-riscv64}" -machine virt -bios "$UCORE_BIOS" -smp 1 -m 128 \
    -display none -serial stdio -monitor none -kernel build/tests/malloc.elf > "$log"
tr -d '\r' < "$log" | tail -3 | sort > build/tests/malloc.actual
diff -u - build/tests/malloc.actual <<'EXPECTED'
Shutdown.
U-mode print_a exited with status 0
U-mode print_b exited with status 0
EXPECTED
echo "User malloc passed: alignment, split, merge, failure and heap release."
