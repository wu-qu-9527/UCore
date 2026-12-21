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
cc -std=c11 -Wall -Wextra -Werror -O2 tests/ucfs.c src/ucfs.c src/ucfs_alloc.c -o build/tests/ucfs
build/tests/ucfs "$image"
echo "UCFS mount passed."
# 独立生成不连续的两个数据块和一个空文件。
python3 - "$image" "$work/sample.raw" <<'PY'
import struct
import sys
from pathlib import Path
raw = bytearray(Path(sys.argv[1]).read_bytes())
struct.pack_into("<II", raw, 28, 2042, 62)
raw[4096] |= (1 << 4) | (1 << 7)
struct.pack_into("<IIII", raw, 8192, 1, 4100, 7, 4)
struct.pack_into("<I", raw, 8192 + 64, 1)
struct.pack_into("<I32s", raw, 12288, 1, b"sample")
struct.pack_into("<I32s", raw, 12288 + 63 * 64, 2, b"empty")
raw[7*4096:8*4096] = bytes(range(256)) * 16
raw[4*4096:4*4096+4] = b"tail"
Path(sys.argv[2]).write_bytes(raw)
PY
build/tests/ucfs "$work/sample.raw" sample
cc -std=c11 -Wall -Wextra -Werror -O2 tests/ucfs_write.c src/ucfs.c src/ucfs_alloc.c -o build/tests/ucfs_write
build/tests/ucfs_write
echo "UCFS allocation and rollback passed."
