#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
# 与内核使用同一份嵌入汇编和用户 ELF，解析器本身不依赖页池或 RISC-V 指令。
./build.sh build/tests/process_parent.elf build/tests/process_child.elf
cc -std=c11 -Wall -Wextra -O2 -DUSER_TEST -DUSER_PROCESS_TEST -iquote third_party/musl \
    tests/user_apps.c src/user_apps.c tests/user_images.S \
    -Wl,-z,noexecstack -o build/test-user-apps
./build/test-user-apps
