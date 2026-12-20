#!/usr/bin/env bash
set -euo pipefail

CDPATH= cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.."
source ./env.sh
./build.sh
mkdir -p build/tests
work=$(mktemp -d build/tests/storage.XXXXXXXX)
image="$work/disk.raw"
echo "Storage test directory: $work"

# 只创建新的稀疏镜像。两个标记分别占满一个扇区，便于后续验证扇区寻址。
python3 - "$image" <<'PY'
from pathlib import Path
import sys

size = 8 * 1024 * 1024
sector = 512
with Path(sys.argv[1]).open("xb") as disk:
    disk.write(b"UCORE-FIRST".ljust(sector, b"\x55"))
    disk.seek(size - sector)
    disk.write(b"UCORE-LAST".ljust(sector, b"\xaa"))
PY
sha256sum "$image" > "$work/disk.sha256"

drive="if=none,id=disk0,format=raw,file=$image"
disk_args=(
    -global virtio-mmio.force-legacy=false
    # QEMU virt 的 0 号总线位于 0x10001000，在当前 DTS 中排在最后。
    -device virtio-blk-device,drive=disk0,bus=virtio-mmio-bus.0
)

# dumpdtb 只导出设备树，QEMU 随即退出。下面另外执行三次完整启动。
timeout 15 "${QEMU:-qemu-system-riscv64}" -machine "virt,dumpdtb=$work/virt.dtb" \
    -bios "$UCORE_BIOS" -smp 1 -m 128 -display none -monitor none -serial none \
    -kernel build/kernel.elf -drive "$drive" "${disk_args[@]}"
dtc -q -I dtb -O dts -o "$work/virt.dts" "$work/virt.dtb"

# 记录 QEMU 生成的叶节点。传输窗口本身不能说明插槽内是否有块设备。
awk '
    /\{$/ { node = $1; reg = ""; compatible = "" }
    $1 == "reg" { reg = $0; sub(/^[[:space:]]+/, "", reg) }
    $1 == "compatible" && /"virtio,mmio"/ { compatible = $3 }
    $1 == "};" && compatible {
        if (!reg) exit 1
        print node, "compatible =", compatible, reg
        compatible = ""
        count++
    }
    END { if (!count) exit 1 }
' "$work/virt.dts" | tee "$work/virtio-mmio.txt"

echo "Boot without disk"
./tests/boot.sh --qemu-args -global virtio-mmio.force-legacy=false
windows=$(wc -l < "$work/virtio-mmio.txt")
modes=(off on)
for readonly in 0 1; do
    echo "Boot with VirtIO disk (readonly=$readonly)"
    ./tests/boot.sh --expected-virtio-windows "$windows" --expected-block-pa 0x10001000 \
        --expected-sectors 16384 --expected-read-only "$readonly" \
        --qemu-args -drive "$drive,readonly=${modes[readonly]}" "${disk_args[@]}"
done

./build.sh build/tests/storage.elf
# 写测试只挂载本轮创建的副本，原始标记盘始终不变。
cp "$image" "$work/write.raw"
for mode in on off; do
    timeout 15 "${QEMU:-qemu-system-riscv64}" -machine virt -bios "$UCORE_BIOS" -smp 1 -m 128 \
        -display none -serial stdio -monitor none -kernel build/tests/storage.elf \
        -drive "if=none,id=disk0,format=raw,file=$work/write.raw,readonly=$mode" "${disk_args[@]}" > "$work/io-$mode.log"
    grep -q "^Storage probe passed" "$work/io-$mode.log"
    grep -q "^Shutdown\." "$work/io-$mode.log"
    if [[ $mode == on ]]; then
        cmp "$image" "$work/write.raw"
    fi
done
python3 - "$image" "$work/write.raw" <<'PY'
from pathlib import Path
import sys
expected = bytearray(Path(sys.argv[1]).read_bytes())
start = len(expected) // 2
expected[start:start + 512] = bytes(range(256)) * 2
assert Path(sys.argv[2]).read_bytes() == expected
PY
sha256sum --check "$work/disk.sha256"
echo "Storage passed: markers, read-only rejection, sector write, flush and whole-image comparison."
