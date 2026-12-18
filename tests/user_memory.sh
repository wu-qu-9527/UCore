#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p build
cc -std=c11 -Wall -Wextra -O2 -no-pie \
    tests/user_memory.c src/user_memory.c src/arch/riscv/sv39.c src/page_pool.c \
    -Wl,--defsym,__kernel_start=0x40200000,--defsym,__kernel_rw_start=0x40201000 \
    -Wl,--defsym,__kernel_end=0x40202001,--section-start=.test_ram=0x50000000 \
    -o build/test-user-memory
./build/test-user-memory
