#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
source ./env.sh
./build.sh build/tests/process.elf
log=build/tests/process.log
timeout 15 "${QEMU:-qemu-system-riscv64}" -machine virt -bios "$UCORE_BIOS" -smp 1 -m 128 \
    -display none -serial stdio -monitor none -kernel build/tests/process.elf > "$log"
tr -d '\r' < "$log" | tail -3 > build/tests/process.actual
diff -u - build/tests/process.actual <<'EXPECTED'
wait ok
U-mode print_a exited with status 0
Shutdown.
EXPECTED
grep -q '^fork ok' "$log"
grep -q '^exec ok' "$log"
grep -q '^orphan ok' "$log"
grep -q '^User exception scause=0xd .*stval=0x3fffe000' "$log"
echo "Processes passed: fork isolation, exec, waitpid, child faults and slot reuse."
