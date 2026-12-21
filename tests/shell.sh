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
./build.sh build/disk/hello build/disk/fault build/disk/status build/disk/ask \
    build/disk/save build/disk/show build/disk/ls build/disk/pwd
work=$(mktemp -d build/shell.XXXXXXXX)
echo "Shell test directory: $work"
cc -std=c11 -Wall -Wextra -O2 tools/mkfs.c -o "$work/mkfs"
python3 tools/image.py --mkfs "$work/mkfs" "$work/disk.raw" hello=build/disk/hello \
    fault=build/disk/fault status=build/disk/status ask=build/disk/ask save=build/disk/save show=build/disk/show \
    ls=build/disk/ls pwd=build/disk/pwd .hidden=build/disk/hello
PYTHONPATH=tests python3 -B - "$work" <<'PY'
from pathlib import Path
from serial_session import qemu
import sys

work = Path(sys.argv[1])
prompt = b"ucore> "


def check_directory(guest, note=False):
    guest.send(b"pwd\n")
    assert guest.expect(prompt).replace(b"\r", b"") == (
        b"pwd\n/\nU-mode pwd exited with status 0\nucore> ")
    guest.send(b"ls\n")
    names = b"hello\nfault\nstatus\nask\nsave\nshow\nls\npwd\n"
    if note:
        names += b"note\n"
    assert guest.expect(prompt).replace(b"\r", b"") == (
        b"ls\n" + names + b"U-mode ls exited with status 0\nucore> ")


with qemu("build/shell.elf", work / "commands.log", work / "disk.raw") as guest:
    guest.expect(prompt)
    check_directory(guest)
    guest.send(b"help\n")
    assert guest.expect(prompt).replace(b"\r", b"") == b"help\nhelp  exit  <program>\nucore> "
    for command, output in [(b"missing", b"cannot execute: missing"), (b"fault", b"exit status 139"),
                            (b"status", b"exit status 42"), (b"hello", b"Hello from UCFS!")]:
        guest.send(command + b"\n")
        response = guest.expect(prompt).replace(b"\r", b"")
        assert response.startswith(command + b"\n") and output in response.split(b"\n")[1:]
        if command == b"hello":
            assert response.endswith(b"Hello from UCFS!\nU-mode hello exited with status 0\nucore> ")
    guest.send(b"ask\r\n")
    assert prompt not in guest.expect(b"child input> ")
    guest.send(b"z")
    assert b"child received z" in guest.expect(prompt)
    for note in (b"first long note", b"short"):
        guest.send(b"save\r\n")
        guest.expect(b"note> ")
        guest.send(note + b"\r\n")
        assert guest.expect(prompt).replace(b"\r", b"") == (
            note + b"\nsaved\nU-mode save exited with status 0\nucore> ")
        guest.send(b"show\n")
        result = guest.expect(prompt).replace(b"\r", b"")
        assert b"\n" + note + b"\n" in result
    guest.send(b"exit\n")
    guest.expect(b"U-mode shell exited with status 0")
    guest.shutdown()

before = (work / "disk.raw").read_bytes()
with qemu("build/shell.elf", work / "readonly.log", work / "disk.raw", True) as guest:
    guest.expect(prompt)
    check_directory(guest, note=True)
    guest.send(b"show\n")
    assert b"\nshort\n" in guest.expect(prompt).replace(b"\r", b"")
    guest.send(b"save\n")
    guest.expect(b"note> ")
    guest.send(b"must not persist\n")
    assert b"cannot open note for writing" in guest.expect(prompt)
    guest.send(b"exit\n")
    guest.expect(b"U-mode shell exited with status 0")
    guest.shutdown()
assert (work / "disk.raw").read_bytes() == before
PY
echo "Shell passed: ls, pwd, foreground commands, CRLF handoff, error recovery and read-only restart."
