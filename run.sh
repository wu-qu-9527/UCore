#!/usr/bin/env bash
set -euo pipefail

CDPATH= cd -- "$(dirname -- "${BASH_SOURCE[0]}")"
if [[ ${1:-} != --kernel ]]; then
    exec ./shell.sh "$@"
fi
shift
source ./env.sh

if [[ ! -f build/kernel.elf ]]; then
    printf 'Kernel image is missing. Run ./build.sh first.\n' >&2
    exit 1
fi

qemu=${QEMU:-qemu-system-riscv64}
if ! command -v -- "$qemu" >/dev/null; then
    printf 'QEMU executable not found: %s. See the Linux setup in AGENTS.md.\n' "$qemu" >&2
    exit 127
fi

exec "$qemu" -machine virt -bios "$UCORE_BIOS" -smp 2 -nographic -kernel build/kernel.elf "$@"
