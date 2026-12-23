#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p build
for test in virtio_mmio virtio_queue virtio_io; do
    cc -std=c11 -Wall -Wextra -O2 "tests/$test.c" src/virtio_mmio.c src/virtio_net.c src/page_pool.c -o "build/test-$test"
    timeout 5 "build/test-$test"
done
echo "VirtIO MMIO passed: probe, negotiation, queue setup, reset and page ownership."
