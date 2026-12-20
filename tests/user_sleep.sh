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
for task in test_a test_b; do
    [[ $(grep -Ec "^Loaded user ELF: $task entry=0x[0-9a-f]+ segments=3 pages=[1-9][0-9]*" "$log") == 1 ]]
done
tr -d '\r' < "$log" | tail -8 > build/tests/sleep.actual
diff -u - build/tests/sleep.actual <<'EXPECTED'
A sleep
B sleep
B awake
A awake
U-mode test_a exited with status 0
B done
U-mode test_b exited with status 0
Shutdown.
EXPECTED
echo "Task sleep passed: distinct PIDs, idle wakeup and preemption."
