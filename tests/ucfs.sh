#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p build/tests
cc -std=c11 -Wall -Wextra -Werror -O2 tests/ucfs_format.c -o build/tests/ucfs_format
build/tests/ucfs_format
cc -std=c11 -Wall -Wextra -Werror -O2 tools/mkfs.c -o build/mkfs
work=$(mktemp -d build/tests/ucfs.XXXXXXXX)
image="$work/empty.raw"
build/mkfs "$image" 2048
if build/mkfs "$image" 5 2>/dev/null; then exit 1; fi
for blocks in 4 32769 12x; do
    if build/mkfs "$work/bad.raw" "$blocks" 2>/dev/null; then exit 1; fi
    test ! -e "$work/bad.raw"
done
python3 - "$image" <<'PY'
from pathlib import Path
import struct
import sys
raw = Path(sys.argv[1]).read_bytes()
assert len(raw) == 8 * 1024 * 1024
assert struct.unpack_from("<4s8I", raw) == (b"UCFS", 1, 2048, 1, 2, 3, 4, 2044, 64)
assert not any(raw[36:4096]) and raw[4096] == 15 and not any(raw[4097:])
PY
echo "UCFS format and exclusive image creation passed."
cc -std=c11 -Wall -Wextra -Werror -O2 tests/ucfs.c src/ucfs.c -o build/tests/ucfs
build/tests/ucfs "$image"
echo "UCFS mount passed."
