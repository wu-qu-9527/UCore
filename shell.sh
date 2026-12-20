#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"
source ./env.sh
if (( $# > 1 )); then
    echo "Usage: ./shell.sh [--no-disk | existing-image]" >&2
    exit 1
fi
./build.sh build/shell.elf
disk=()
if [[ ${1:-} != --no-disk ]]; then
    image=${1:-build/shell.raw}
    # 首次启动只创建默认镜像，显式传入的路径必须已存在。
    if (( $# == 0 )) && [[ ! -e $image ]]; then
        ./build.sh build/disk/hello build/disk/save build/disk/show
        cc -std=c11 -Wall -Wextra -O2 tools/mkfs.c -o build/mkfs
        python3 tools/image.py "$image" hello=build/disk/hello save=build/disk/save show=build/disk/show
    fi
    [[ -f $image ]] || { echo "Missing image: $image" >&2; exit 1; }
    disk=(-global virtio-mmio.force-legacy=false
          -drive "if=none,id=disk0,format=raw,file=${image//,/,,}"
          -device virtio-blk-device,drive=disk0,bus=virtio-mmio-bus.0)
fi
exec "${QEMU:-qemu-system-riscv64}" -machine virt -bios "$UCORE_BIOS" -smp 1 -m 128 \
    -display none -serial stdio -monitor none -kernel build/shell.elf "${disk[@]}"
