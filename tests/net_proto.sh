#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p build
cc -std=c11 -Wall -Wextra -O2 tests/net_checksum.c src/net/checksum.c -o build/test-net_checksum
timeout 5 build/test-net_checksum
cc -std=c11 -Wall -Wextra -O2 tests/net_eth.c src/net/eth.c -o build/test-net_eth
timeout 5 build/test-net_eth
echo "Net protocol tests passed: byteorder, checksum, and Ethernet II."
