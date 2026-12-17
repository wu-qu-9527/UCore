#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
source ./env.sh
./build.sh build/tests/faults.elf
log=build/tests/faults.log
timeout 15 "${QEMU:-qemu-system-riscv64}" -machine virt -bios "$UCORE_BIOS" -smp 1 -m 128 \
    -display none -serial stdio -monitor none -kernel build/tests/faults.elf > "$log"
tr -d '\r' < "$log" | grep -E '^(User exception|U-mode|Shutdown\.)' | \
    sed -E 's/ sepc=0x[0-9a-f]+//' > build/tests/faults.actual
diff -u - build/tests/faults.actual <<'EXPECTED'
User exception scause=0xf stval=0x11000
U-mode print_a exited with status -1
User exception scause=0xd stval=0x3fffe000
U-mode print_b exited with status -1
Shutdown.
EXPECTED
echo "User faults passed: read-only store and stack guard load."
