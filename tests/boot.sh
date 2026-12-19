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
parser.add_argument("--expected-virtio-windows", type=int)
parser.add_argument("--expected-block-pa", type=lambda value: int(value, 0))
parser.add_argument("--qemu-args", nargs=argparse.REMAINDER, default=[],
                    help="append the remaining arguments to QEMU for device tests")
args = parser.parse_args(sys.argv[3:])
memory_mib = args.memory_mib
if memory_mib <= 0:
    parser.error("memory_mib must be positive")

kernel = Path("build/kernel.elf")
if not kernel.is_file():
    fail(f"{kernel} is missing. Run ./build.sh first.")

command = [
    # Virtual instruction time keeps preemption observable on fast hosts.
    qemu, "-machine", "virt", "-bios", bios, "-smp", "1", "-m", str(memory_mib),
    "-icount", "shift=8",
    "-display", "none", "-serial", "stdio", "-monitor", "none", "-kernel", str(kernel),
    *args.qemu_args,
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

if args.expected_virtio_windows is not None:
    expected = f"VirtIO MMIO windows={args.expected_virtio_windows}"
    if lines.count(expected) != 1:
        fail(f"expected the device tree to report {expected}.", result)

memory_bytes = memory_mib * 1024 * 1024
memory_end = 0x80000000 + memory_bytes
region = f"RAM region base=0x80000000 end=0x{memory_end:x} size=0x{memory_bytes:x}"
total = f"RAM total {memory_mib} MiB ({memory_bytes} bytes)"
if region not in lines or total not in lines:
    fail(f"expected the kernel to report {memory_mib} MiB from the device tree.", result)

output = "\n".join(lines)
pool_log = re.search(r"^Physical page pool initialized pages=([1-9][0-9]*)$", output, re.MULTILINE)
if pool_log is None or int(pool_log[1]) * 4096 >= memory_bytes:
    fail("expected a physical page pool that excludes reserved RAM.", result)

root_log = re.search(r"^Sv39 initialized root=0x([0-9a-f]+)$", output, re.MULTILINE)
if root_log is None:
    fail("expected an initialized Sv39 root page table.", result)
root_address = int(root_log[1], 16)
if not 0x80200000 <= root_address < memory_end or root_address % 4096:
    fail("Sv39 root page table is outside kernel RAM or unaligned.", result)

satp = (8 << 60) | (root_address >> 12)
enabled = f"Sv39 enabled satp=0x{satp:x}"
if enabled not in lines:
    fail("expected Sv39 to be active before entering U-mode.", result)
probe_index = lines.index(enabled) + 1
probes = [line for line in lines if line.startswith("VirtIO block device ")]
if len(probes) != 1 or lines[probe_index] != probes[0]:
    fail("expected one VirtIO block probe after enabling Sv39.", result)
if args.expected_block_pa is None:
    if probes[0] != "VirtIO block device absent":
        fail("expected no modern VirtIO disk.", result)
else:
    disk = re.fullmatch(r"VirtIO block device pa=0x([0-9a-f]+) va=0x([0-9a-f]+)", probes[0])
    if disk is None or int(disk[1], 16) != args.expected_block_pa:
        fail("unexpected VirtIO block device address.", result)
    if not 0x40000000 <= int(disk[2], 16) < 0x40200000:
        fail("VirtIO block device is outside the shared MMIO window.", result)
print(probes[0])
load_start = probe_index + 1
apps = ("print_a", "print_b")
for index, name in enumerate(apps, start=load_start):
    pattern = rf"Loaded user ELF: {name} entry=0x[0-9a-f]+ segments=3 pages=[1-9][0-9]*"
    if index >= len(lines) or not re.fullmatch(pattern, lines[index]):
        fail(f"expected ELF entry and segment details for {name} before scheduling.", result)
app_lines = lines[load_start + len(apps):]
if any("Loaded user ELF:" in line for line in app_lines):
    fail("expected each user ELF to load only once.", result)
# App characters can share a line with the kernel's exit message.
entries = [re.fullmatch(r"([AB]*)(.*)", line).groups() for line in app_lines]
letters = "".join(prefix for prefix, _ in entries)
messages = [message for _, message in entries if message]
expected_messages = ["Shutdown.", "U-mode print_a exited with status 0", "U-mode print_b exited with status 0"]
if not app_lines or app_lines[-1] != "Shutdown." or sorted(messages) != expected_messages:
    fail("expected both apps to exit successfully before shutdown.", result)
if letters.count("A") != 10000 or letters.count("B") != 10000:
    fail("expected 10000 A characters and 10000 B characters.", result)
if not re.search(r"AB+A+B", letters):
    fail("expected both apps to resume after timer preemption.", result)

print(f"Boot test passed: S-mode, {memory_mib} MiB RAM, one load per ELF, and isolated user stacks across preemption.")
PY
