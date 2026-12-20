#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p build/tests
cc -std=c11 -Wall -Wextra -Werror -O2 tests/ucfs_format.c -o build/tests/ucfs_format
build/tests/ucfs_format
