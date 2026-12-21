"""Build a new UCFS image from a freshly formatted disk and NAME=PATH pairs."""
import argparse
from pathlib import Path
import struct
import subprocess
import tempfile


def make_image(mkfs, target, blocks, entries):
    with tempfile.TemporaryDirectory(dir=target.parent) as work:
        empty = Path(work) / "empty.raw"
        subprocess.run([mkfs, empty, str(blocks)], check=True)
        raw = bytearray(empty.read_bytes())

    names = set()
    first = 4
    for index, entry in enumerate(entries):
        name, sep, source = entry.partition("=")
        name = name.encode()
        if not sep or not 1 <= len(name) <= 31 or b"/" in name or name in (b".", b"..") or name in names:
            raise ValueError(f"invalid or duplicate entry: {entry}")
        names.add(name)
        if index >= 64:
            raise ValueError("directory full")
        with Path(source).open("rb") as f:
            data = f.read(32769)
        if len(data) > 32768:
            raise ValueError(f"{source} exceeds the 32 KiB file limit")
        end = first + (len(data) + 4095) // 4096
        if end > blocks:
            raise ValueError("disk full")
        for block in range(first, end):
            raw[4096 + block // 8] |= 1 << (block % 8)
        struct.pack_into("<II", raw, 8192 + index * 64, 1, len(data))
        for slot, block in enumerate(range(first, end)):
            struct.pack_into("<I", raw, 8192 + index * 64 + 8 + slot * 4, block)
        struct.pack_into("<I32s", raw, 12288 + index * 64, index + 1, name)
        raw[first * 4096:first * 4096 + len(data)] = data
        first = end
    struct.pack_into("<II", raw, 28, blocks - first, 64 - len(names))
    with target.open("xb") as f:
        f.write(raw)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--mkfs", default="build/mkfs")
    parser.add_argument("--blocks", type=int, default=2048)
    parser.add_argument("target", type=Path)
    parser.add_argument("entries", nargs="+")
    args = parser.parse_args()
    try:
        make_image(args.mkfs, args.target, args.blocks, args.entries)
    except (OSError, ValueError, subprocess.CalledProcessError) as error:
        parser.error(str(error))
