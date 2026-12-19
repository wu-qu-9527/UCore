#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p build
cc -std=c11 -Wall -Wextra -O2 tests/kmalloc.c src/kmalloc.c src/page_pool.c -o build/test-kmalloc
./build/test-kmalloc
echo "Kernel heap passed: alignment, reuse, exhaustion and page reclaim."
