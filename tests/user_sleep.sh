#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
source ./env.sh
./build.sh build/tests/sleep.elf
log=build/tests/sleep.log
# 每条指令推进 32 ns。两个任务都睡眠时，QEMU 可在 wfi 期间推进虚拟时间。
timeout 15 "${QEMU:-qemu-system-riscv64}" -machine virt -bios "$UCORE_BIOS" -smp 1 -m 128 \
    -icount shift=5,sleep=off -display none -serial stdio -monitor none \
    -kernel build/tests/sleep.elf > "$log"
tr -d '\r' < "$log" | tail -8 > build/tests/sleep.actual
diff -u - build/tests/sleep.actual <<'EXPECTED'
A sleep
B sleep
B awake
A awake
U-mode print_a exited with status 0
B done
U-mode print_b exited with status 0
Shutdown.
EXPECTED
echo "Task sleep passed: distinct PIDs, idle wakeup and preemption."
