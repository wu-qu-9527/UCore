#!/usr/bin/env bash
set -euo pipefail

CDPATH= cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.."
source ./env.sh

exec python3 - "${QEMU:-qemu-system-riscv64}" "$UCORE_BIOS" "$@" <<'PY'
import argparse
from pathlib import Path
import re
import subprocess
import sys


def fail(message, process=None):
    print(f"Boot test failed: {message}", file=sys.stderr)
    if process is not None:
        for output in (process.stdout, process.stderr):
            if output:
                print(output.decode(errors="replace").rstrip(), file=sys.stderr)
    raise SystemExit(1)


qemu, bios = sys.argv[1:3]
parser = argparse.ArgumentParser(prog="tests/boot.sh")
parser.add_argument("memory_mib", nargs="?", type=int, default=128)
memory_mib = parser.parse_args(sys.argv[3:]).memory_mib
if memory_mib <= 0:
    parser.error("memory_mib must be positive")

kernel = Path("build/kernel.elf")
if not kernel.is_file():
    fail(f"{kernel} is missing. Run ./build.sh first.")

command = [
    qemu, "-machine", "virt", "-bios", bios, "-smp", "1", "-m", str(memory_mib),
    "-display", "none", "-serial", "stdio", "-monitor", "none", "-kernel", str(kernel),
]
try:
    result = subprocess.run(command, stdin=subprocess.DEVNULL, capture_output=True, timeout=15)
except subprocess.TimeoutExpired as error:
    fail("QEMU did not shut down within 15 seconds.", error)
except OSError as error:
    fail(f"could not start {qemu}: {error}")

lines = result.stdout.decode(errors="replace").splitlines()
if result.returncode != 0:
    fail("expected a clean shutdown.", result)
if "Privilege mode: S-mode" not in lines:
    fail("expected the kernel to report S-mode.", result)

memory_bytes = memory_mib * 1024 * 1024
memory_end = 0x80000000 + memory_bytes
region = f"RAM region base=0x80000000 end=0x{memory_end:x} size=0x{memory_bytes:x}"
total = f"RAM total {memory_mib} MiB ({memory_bytes} bytes)"
if region not in lines or total not in lines:
    fail(f"expected the kernel to report {memory_mib} MiB from the device tree.", result)

output = "\n".join(lines)
root_log = re.search(r"^Sv39 initialized root=0x([0-9a-f]+)$", output, re.MULTILINE)
if root_log is None:
    fail("expected an initialized Sv39 root page table.", result)
root_address = int(root_log[1], 16)
if not 0x80200000 <= root_address < memory_end or root_address % 4096:
    fail("Sv39 root page table is outside kernel RAM or unaligned.", result)

satp = (8 << 60) | (root_address >> 12)
enabled = f"Sv39 enabled satp=0x{satp:x}"
timer_ticks = re.findall(r"^Timer tick ([0-9]+)$", output, re.MULTILINE)
if timer_ticks != ["1", "2", "3"]:
    fail("expected timer ticks 1, 2, and 3 in order.", result)
if enabled not in lines or lines.index(enabled) >= lines.index("Timer tick 1"):
    fail("expected Sv39 to be active before timer interrupts.", result)

greeting = "Hello, I'm ug!"
user_awake = "Woke up in U-mode."
user_exit = "U-mode program exited with status 0"
if (lines.count(greeting) != 1 or user_awake not in lines or user_exit not in lines or
        not lines.index(enabled) < lines.index(greeting) < lines.index(user_awake) <
        lines.index(user_exit) < lines.index("Timer tick 1")):
    fail("expected one U-mode greeting, wakeup, and successful exit before the kernel timer test.", result)
if "Shutdown." not in lines or lines.index("Shutdown.") <= lines.index("Timer tick 3"):
    fail("expected the kernel to return from the last timer interrupt and shut down.", result)

print(f"Boot test passed: S-mode, {memory_mib} MiB RAM, active Sv39, U-mode greeting, sleep and exit, "
      "three timer ticks, and clean shutdown.")
PY
