import os
from shutil import which

from SCons.Script import ARGUMENTS, Default, Environment, Exit, SConsignFile


default_compiler = "riscv64-unknown-elf-gcc"
if os.name == "nt":
    default_compiler += ".exe"
compiler_name = ARGUMENTS.get("COMPILER", default_compiler)
compiler = which(compiler_name)
if compiler is None:
    setup = "Load env.ps1 in PowerShell first." if os.name == "nt" else "See the Linux setup in AGENTS.md."
    print(f"Compiler not found: {compiler_name}. {setup}")
    Exit(1)

arch_flags = ["-march=rv64imac_zicsr_zicntr", "-mabi=lp64", "-mcmodel=medany", "-mno-relax"]
compile_flags = arch_flags + [
    "-msmall-data-limit=0", "-ffreestanding", "-fno-stack-protector", "-fno-pie",
    "-Wall", "-Wextra", "-O2", "-g",
]
riscv_dir = "src/arch/riscv"
linker_script = f"{riscv_dir}/kernel.ld"

env = Environment(
    tools=["cc", "as", "gnulink"],
    ENV=os.environ.copy(),
    CC=[compiler],
    CCFLAGS=compile_flags,
    ASPPFLAGS=compile_flags,
    # SCons may treat .S as .s on a case-insensitive filesystem.
    ASCOM="$ASPPCOM",
    LINK="$CC",
    LINKFLAGS=arch_flags + ["-no-pie", "-nostdlib", "-Wl,--build-id=none", "-T", linker_script],
    OBJSUFFIX=".o",
    PROGSUFFIX="",
)

SConsignFile("build/.sconsign")
objects = [
    env.Object("build/boot.o", f"{riscv_dir}/boot.S"),
    env.Object("build/fdt.o", f"{riscv_dir}/fdt.c"),
    env.Object("build/sbi.o", f"{riscv_dir}/sbi.c"),
    env.Object("build/sv39.o", f"{riscv_dir}/sv39.c"),
    env.Object("build/timer.o", f"{riscv_dir}/timer.c"),
    env.Object("build/trap.o", f"{riscv_dir}/trap.c"),
    env.Object("build/trap_entry.o", f"{riscv_dir}/trap.S"),
    env.Object("build/user_ecall.o", f"{riscv_dir}/user_ecall.S"),
    env.Object("build/kernel.o", "src/kernel.c"),
    env.Object("build/kprintf.o", "src/kprintf.c"),
    env.Object("build/user_hello.o", "src/user/hello.c"),
    env.Object("build/user_sleep.o", "src/user/sleep.c"),
    env.Object("build/user_shutdown.o", "src/user/shutdown.c"),
    env.Object("build/user_syscall.o", "src/user/syscall.c"),
]
kernel = env.Program("build/kernel.elf", objects)
env.Depends(kernel, linker_script)
Default(kernel)
