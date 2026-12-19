#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
source ./env.sh
mkdir -p build
cc -std=c11 -Wall -Wextra -Ithird_party/libfdt tests/fdt.c src/arch/riscv/fdt.c \
    third_party/libfdt/{fdt,fdt_ro,fdt_check}.c -o build/test-fdt

dtc -I dts -O dtb -o build/test-fdt.dtb <<'DTS'
/dts-v1/;
/memreserve/ 0x2000 0x100;
/ {
    #address-cells = <2>;
    #size-cells = <1>;
    memory@100000000 {
        device_type = "memory";
        reg = <1 0 0x8000>, <0 0x2000 0x2000>;
    };
    memory@5000 {
        device_type = "memory";
        status = "disabled";
        reg = <0 0x5000 0x1000>;
    };
    reserved-memory {
        #address-cells = <2>;
        #size-cells = <1>;
        ranges;
        buffer@3000 { reg = <0 0x3000 0x1000>; };
        buffer@4000 { status = "disabled"; reg = <0 0x4000 0x1000>; };
    };
};
DTS
./build/test-fdt < build/test-fdt.dtb

# 把 RAM 放在设备之后，验证冲突检查不依赖节点顺序。部分反例有意使用错误的 reg。
check_mmio() {
    local expected=$1 nodes=$2
    dtc -q -I dts -O dtb -o build/test-mmio.dtb <<DTS
/dts-v1/;
/ {
    #address-cells = <2>;
    #size-cells = <1>;
    $nodes
    memory@80000000 { device_type = "memory"; reg = <0 0x80000000 0x100000>; };
};
DTS
    ./build/test-fdt "$expected" < build/test-mmio.dtb
}

check_mmio mixed '
    device@100000001 { compatible = "vendor,test", "virtio,mmio"; reg = <1 1 0x100>; };
    other@3000 { compatible = "virtio,mmio-extra"; };
    soc {
        #address-cells = <1>;
        #size-cells = <1>;
        ranges;
        device@1000 { compatible = "virtio,mmio"; status = "okay"; reg = <0x1000 0x1000>; };
        bus {
            #address-cells = <1>;
            #size-cells = <2>;
            ranges;
            device@2000 { compatible = "virtio,mmio"; status = "ok"; reg = <0x2000 0 0x1000>; };
        };
    };'
check_mmio empty '
    device@0 { compatible = "virtio,mmio"; status = "disabled"; };
    bus { status = "disabled"; device@1 { compatible = "virtio,mmio"; }; };'

check_mmio invalid 'device@7ffff800 { compatible = "virtio,mmio"; reg = <0 0x7ffff800 0x1000>; };'
check_mmio invalid 'device@80000000 { compatible = "virtio,mmio"; reg = <0 0x80000000 0x1000>; };'

for reg in '' '<0 1>' '<0 1 0>' '<0xffffffff 0xffffffff 1>' '<0 1 1>, <0 2 1>'; do
    check_mmio invalid "device@1 { compatible = \"virtio,mmio\"; ${reg:+reg = $reg;} };"
done
for address in 0x1000 0x1800; do
    check_mmio invalid "
        a@1000 { compatible = \"virtio,mmio\"; reg = <0 0x1000 0x1000>; };
        b@$address { compatible = \"virtio,mmio\"; reg = <0 $address 0x1000>; };"
done
for bus in '' 'ranges = <0 0 0 0x1000>;' 'ranges; #size-cells = <3>;'; do
    check_mmio invalid "bus {
        #address-cells = <1>;
        $bus
        device@1 { compatible = \"virtio,mmio\"; reg = <1 1>; };
    };"
done

nodes=''
for ((i = 0; i < 64; ++i)); do
    nodes+="device@$i { compatible = \"virtio,mmio\"; reg = <0 $i 1>; };"
done
check_mmio full "$nodes"
check_mmio invalid "$nodes extra@100 { compatible = \"virtio,mmio\"; reg = <0 100 1>; };"
echo "FDT passed: memory, reservations and VirtIO MMIO windows."
