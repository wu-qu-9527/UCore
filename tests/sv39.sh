#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p build
# 模拟内核镜像和页池的恒等映射，页池须位于任务私有的第一个 GiB 之外。
cc -std=c11 -Wall -Wextra -O2 -no-pie tests/sv39.c src/address_space.c src/user_memory.c src/arch/riscv/sv39.c src/page_pool.c \
    -Wl,--defsym,__kernel_start=0x40200000,--defsym,__kernel_rw_start=0x40201000 \
    -Wl,--defsym,__kernel_end=0x40202001,--section-start=.test_ram=0x50000000 \
    -o build/test-sv39
./build/test-sv39
