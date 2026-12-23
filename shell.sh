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
net=()
while (( $# )); do
    case $1 in
    --no-disk)
        disk=(none)
        shift
        ;;
    --net)
        if [[ -n ${UCORE_NET_SOCK:-} ]]; then
            net=(-global virtio-mmio.force-legacy=false
                 -netdev "stream,id=net0,addr.type=unix,addr.path=$UCORE_NET_SOCK"
                 -device virtio-net-device,netdev=net0,bus=virtio-mmio-bus.1,mac=52:54:00:12:34:56)
        elif "$qemu" -netdev help 2>&1 | grep -qx "user"; then
            net=(-global virtio-mmio.force-legacy=false
                 -netdev user,id=net0
                 -device virtio-net-device,netdev=net0,bus=virtio-mmio-bus.1,mac=52:54:00:12:34:56)
        else
            net=(-global virtio-mmio.force-legacy=false
                 -netdev hubport,id=net0,hubid=0
                 -device virtio-net-device,netdev=net0,bus=virtio-mmio-bus.1,mac=52:54:00:12:34:56)
        fi
        shift
        ;;
    *)
        break
        ;;
    esac
done
if [[ ${disk[0]:-} == none ]]; then
    disk=()
else
    image=build/shell.raw
    # 首次启动只创建默认镜像，显式传入的路径必须已存在。
    if (( $# )) && [[ $1 != -* ]]; then
        image=$1
        shift
    elif [[ ! -e $image ]]; then
        ./build.sh build/disk/hello build/disk/save build/disk/show build/disk/ls build/disk/pwd \
            build/disk/ping build/disk/udp_echo
        cc -std=c11 -Wall -Wextra -O2 tools/mkfs.c -o build/mkfs
        python3 tools/image.py "$image" hello=build/disk/hello save=build/disk/save show=build/disk/show \
            ls=build/disk/ls pwd=build/disk/pwd ping=build/disk/ping udp_echo=build/disk/udp_echo
    fi
    [[ -f $image ]] || { echo "Missing image: $image" >&2; exit 1; }
    disk=(-global virtio-mmio.force-legacy=false
          -drive "if=none,id=disk0,format=raw,file=${image//,/,,}"
          -device virtio-blk-device,drive=disk0,bus=virtio-mmio-bus.0)
fi
exec "$qemu" -machine virt -bios "$UCORE_BIOS" -smp 1 -m 128 \
    -display none -serial stdio -monitor none -kernel build/shell.elf "${disk[@]}" "${net[@]}" "$@"
