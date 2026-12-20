#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p build
cc -std=c11 -Wall -Wextra -O2 tests/virtio_mmio.c src/virtio_mmio.c -o build/test-virtio-mmio
timeout 5 ./build/test-virtio-mmio
echo "VirtIO MMIO passed: bounds, probing, negotiation, capacity and timeouts."
