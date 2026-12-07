# Repository Guidelines

## Project Structure

UCore is a freestanding RV64 kernel that boots through OpenSBI on QEMU’s `virt` machine. `src/kernel.c` contains the C entry point and SBI calls. `src/arch/riscv/boot.S` sets up the stack and enters C, while `src/arch/riscv/kernel.ld` defines the ELF entry point and memory layout. `SConstruct` builds the kernel and separately links the apps in `usr/` into `build/usr/*.elf`. The kernel embeds the ELF files and starts each app using its ELF entry address. `tests/boot.sh` and `tests/boot.ps1` run the boot smoke test, and `doc/` explains the ELF format and OpenSBI handoff.

## Build, Run, and Test

### Linux

Install the tools on Ubuntu 24.04.

```bash
sudo apt update
sudo apt install qemu-system-misc opensbi gcc-riscv64-unknown-elf binutils-riscv64-unknown-elf scons python3 device-tree-compiler
```

Run these commands from the repository root.

```bash
./build.sh
./tests/boot.sh
./run.sh
```

`build.sh` invokes SCons and produces `build/kernel.elf`. `tests/boot.sh` checks serial output and clean shutdown with 128 MiB of guest RAM by default. Pass the size in MiB to change it, for example `./tests/boot.sh 256`. `run.sh` attaches the QEMU console and accepts additional QEMU arguments.

The scripts load `env.sh` automatically. Source it in Bash or Zsh to also use project-local executables in `.tools/linux/bin` from your shell. Set `QEMU` to select a QEMU executable or `UCORE_BIOS` to select a firmware image. When Ubuntu's OpenSBI package is present, the scripts use its `fw_dynamic.bin`. Otherwise they use QEMU's bundled firmware, which must support the SBI Debug Console extension. To select another compiler, pass `COMPILER=/path/to/compiler` to `./build.sh`.

### Windows

Run these commands from the repository root in PowerShell. The local MSYS2 toolchain provides RISC-V GCC, QEMU, and SCons.

```powershell
. .\env.ps1
.\build.ps1
.\tests\boot.ps1
.\run.ps1
```

Dot-sourcing `env.ps1` adds tools from `.tools/msys64/` to the current shell’s `PATH`. `build.ps1` invokes SCons and produces `build/kernel.elf`. The boot test launches QEMU headlessly and checks serial output and clean shutdown. `run.ps1` runs the kernel with the console attached. Keep generated files and local tools in the ignored `build/` and `.tools/` directories on both platforms.

## Coding Style and Naming

Use four spaces for indentation. In C, put function opening braces on their own line, use `snake_case` for functions and variables, and `UPPER_SNAKE_CASE` for constants such as `SBI_SYSTEM_RESET`. Keep kernel code freestanding and follow the existing SBI calling convention. Keep architecture-specific assembly and linker changes under `src/arch/riscv/`. The build enables `-Wall -Wextra`.

## Testing Guidelines

Build before running the boot smoke test. Use focused checks of observable serial output for boot regressions, and update expectations when output changes intentionally. For entry point or linker changes, also inspect the program headers with `riscv64-unknown-elf-readelf -lW build/kernel.elf` on Linux or `riscv64-unknown-elf-readelf.exe -lW .\build\kernel.elf` on Windows.

## Commits and Pull Requests

Use short, imperative commit subjects, following examples such as `Document the _start symbol size`. Keep each change focused. In a pull request, describe the change and why it is needed, list the verification commands and results, and link any related issue. Include relevant serial output or ELF inspection results for boot and layout changes.
