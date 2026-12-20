#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
source ./env.sh
./build.sh build/shell.elf
cc -std=c11 -Wall -Wextra -Werror tests/command.c usr/command.c -o build/test-command
build/test-command
PYTHONPATH=tests python3 -B - <<'PY'
from serial_session import qemu

with qemu("build/shell.elf", "build/shell-nodisk.log") as guest:
    boot = guest.expect(b"ucore> ")
    assert b"VirtIO block device absent" in boot and boot.count(b"Loaded user ELF:") == 1
    guest.send(b"  help\t\r\nexit bad\n\n")
    assert b"help  exit  <program>" in guest.expect(b"ucore> ")
    assert b"invalid command" in guest.expect(b"ucore> ")
    assert guest.expect(b"ucore> ").replace(b"\r", b"") == b"\nucore> "
    guest.send(b"exit\r")
    assert b"ucore> " not in guest.expect(b"U-mode shell exited with status 0")
    guest.shutdown()
PY
./build.sh build/disk/hello build/disk/fault build/disk/status build/disk/ask
work=$(mktemp -d build/shell.XXXXXXXX)
cc -std=c11 -Wall -Wextra -O2 tools/mkfs.c -o "$work/mkfs"
python3 tools/image.py --mkfs "$work/mkfs" "$work/disk.raw" hello=build/disk/hello \
    fault=build/disk/fault status=build/disk/status ask=build/disk/ask
PYTHONPATH=tests python3 -B - "$work" <<'PY'
from pathlib import Path
from serial_session import qemu
import sys

work = Path(sys.argv[1])
prompt = b"ucore> "
with qemu("build/shell.elf", work / "commands.log", work / "disk.raw") as guest:
    guest.expect(prompt)
    for command, output in [(b"missing", b"cannot execute: missing"), (b"fault", b"exit status -1"),
                            (b"status", b"exit status 42"), (b"hello", b"Hello from UCFS!")]:
        guest.send(command + b"\n")
        assert output in guest.expect(prompt)
    guest.send(b"ask\n")
    assert prompt not in guest.expect(b"child input> ")
    guest.send(b"z")
    assert b"child received z" in guest.expect(prompt)
    guest.send(b"exit\n")
    guest.shutdown()
PY
