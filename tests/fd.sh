#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p build/tests
cc -std=c11 -Wall -Wextra -Werror -O2 tests/fd.c src/fd.c -o build/tests/fd
build/tests/fd
