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
