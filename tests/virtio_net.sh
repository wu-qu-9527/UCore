#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p build
cc -std=c11 -Wall -Wextra -O2 tests/virtio_net.c src/virtio_net.c src/virtio_mmio.c src/page_pool.c \
    -o build/test-virtio_net
timeout 5 build/test-virtio_net
echo "VirtIO Net passed: negotiation, MAC jitter, dual queues, reset quarantine and page ownership."
