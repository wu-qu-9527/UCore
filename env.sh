#!/usr/bin/env bash

# Source this file in Bash or Zsh to use the project tools interactively.
if [ -n "${ZSH_VERSION:-}" ]; then
    ucore_env_file=${(%):-%N}
else
    ucore_env_file=${BASH_SOURCE[0]}
fi

ucore_tools_bin="$(CDPATH= cd -- "$(dirname -- "$ucore_env_file")" && pwd)/.tools/linux/bin"
if [ -d "$ucore_tools_bin" ]; then
    case ":$PATH:" in
        *":$ucore_tools_bin:"*) ;;
        *) export PATH="$ucore_tools_bin:$PATH" ;;
    esac
fi
unset ucore_env_file ucore_tools_bin

# Prefer Ubuntu's OpenSBI package, which supports the kernel's debug console.
if [ -z "${UCORE_BIOS:-}" ]; then
    UCORE_BIOS=/usr/lib/riscv64-linux-gnu/opensbi/generic/fw_dynamic.bin
    if [ ! -r "$UCORE_BIOS" ]; then
        UCORE_BIOS=default
    fi
fi
export UCORE_BIOS
