#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
./build.sh build/disk/hello
cc -std=c11 -Wall -Wextra -O2 tools/mkfs.c -o build/mkfs
work=$(mktemp -d build/image.XXXXXXXX)
echo "UCFS sample" > "$work/text"
python3 tools/image.py "$work/disk.raw" hello=build/disk/hello text="$work/text"
python3 - "$work/disk.raw" <<'PY'
import struct
import sys
from pathlib import Path

raw = Path(sys.argv[1]).read_bytes()
original = Path("build/usr/hello.elf").read_bytes()
elf = Path("build/disk/hello").read_bytes()
used, length, *blocks = struct.unpack_from("<10I", raw, 8192)
assert used == 1 and length == len(elf) <= 32768
assert b"".join(raw[b*4096:(b+1)*4096] for b in blocks if b)[:length] == elf

def layout(data):
    entry, phoff = struct.unpack_from("<QQ", data, 24)
    stride, count = struct.unpack_from("<HH", data, 54)
    loads = []
    for i in range(count):
        kind, flags, offset, va, _, size, mem, _ = struct.unpack_from("<II6Q", data, phoff + i*stride)
        if kind == 1 and mem:
            assert 0x10000 <= va < va + mem <= 0x20000
            loads.append((flags, va, mem, data[offset:offset+size]))
    assert any(flags & 1 and va <= entry < va + len(text) for flags, va, _, text in loads)
    return entry, loads

assert layout(elf) == layout(original)
PY
truncate -s 32769 "$work/large"
reject() {
    if python3 tools/image.py "$work/bad.raw" "$@" 2>/dev/null; then exit 1; fi
    test ! -e "$work/bad.raw"
}
reject .="$work/text"
reject ..="$work/text"
reject a="$work/large"
reject x="$work/text" x="$work/text"
reject --blocks 5 x=build/disk/hello
if python3 tools/image.py "$work/disk.raw" x="$work/text" 2>/dev/null; then exit 1; fi
cc -std=c11 -Wall -Wextra -Werror -O2 -iquote third_party/musl tests/image.c \
    src/user_apps.c src/ucfs.c src/ucfs_alloc.c -o "$work/compare"
"$work/compare" build/disk/hello "$work/disk.raw"
