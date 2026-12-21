#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"
source ./env.sh
qemu=${QEMU:-qemu-system-riscv64}
if ! command -v -- "$qemu" >/dev/null; then
    printf 'QEMU executable not found: %s. See the Linux setup in AGENTS.md.\n' "$qemu" >&2
    exit 127
fi

./build.sh build/shell.elf
disk=()
if [[ ${1:-} == --no-disk ]]; then
    shift
else
    image=build/shell.raw
    # 首次启动只创建默认镜像，显式传入的路径必须已存在。
    if (( $# )) && [[ $1 != -* ]]; then
        image=$1
        shift
    elif [[ ! -e $image ]]; then
        ./build.sh build/disk/hello build/disk/save build/disk/show build/disk/ls build/disk/pwd
        cc -std=c11 -Wall -Wextra -O2 tools/mkfs.c -o build/mkfs
        python3 tools/image.py "$image" hello=build/disk/hello save=build/disk/save show=build/disk/show \
            ls=build/disk/ls pwd=build/disk/pwd
    fi
    [[ -f $image ]] || { echo "Missing image: $image" >&2; exit 1; }
    disk=(-global virtio-mmio.force-legacy=false
          -drive "if=none,id=disk0,format=raw,file=${image//,/,,}"
          -device virtio-blk-device,drive=disk0,bus=virtio-mmio-bus.0)
fi
exec "$qemu" -machine virt -bios "$UCORE_BIOS" -smp 1 -m 128 \
    -display none -serial stdio -monitor none -kernel build/shell.elf "${disk[@]}" "$@"
