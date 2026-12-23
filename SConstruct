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

arch_flags = ["-march=rv64imac_zicsr_zicntr_zifencei", "-mabi=lp64", "-mcmodel=medany", "-mno-relax"]
compile_flags = arch_flags + [
    "-msmall-data-limit=0", "-ffreestanding", "-fno-stack-protector", "-fno-pie",
    "-Wall", "-Wextra", "-O2", "-g",
]
riscv_dir = "src/arch/riscv"
libfdt_dir = "third_party/libfdt"
musl_dir = "third_party/musl"
linker_script = f"{riscv_dir}/kernel.ld"

env = Environment(
    tools=["cc", "as", "gnulink", "compilation_db"],
    ENV=os.environ.copy(),
    CC=[compiler],
    CCFLAGS=compile_flags,
    ASPPFLAGS=compile_flags,
    # SCons may treat .S as .s on a case-insensitive filesystem.
    ASCOM="$ASPPCOM",
    LINK="$CC",
    LINKFLAGS=arch_flags + ["-no-pie", "-nostdlib", "-Wl,--build-id=none"],
    OBJSUFFIX=".o",
    PROGSUFFIX="",
)

SConsignFile("build/.sconsign")
memory = env.Object("build/memory.o", "src/memory.c")
app_linker_script = "usr/app.ld"
app_env = env.Clone()
app_env.Append(LINKFLAGS=["-T", app_linker_script])
app_support = [
    env.Object("build/usr/malloc.o", "usr/malloc.c"),
    memory,
    env.Object("build/usr/syscall.o", "usr/syscall.c"),
    env.Object("build/usr/user_ecall.o", "usr/user_ecall.S"),
]
env.Append(CPPPATH=[libfdt_dir, musl_dir], LINKFLAGS=["-T", linker_script])
libfdt_objects = [
    env.Object(f"build/libfdt/{name}.o", f"{libfdt_dir}/{name}.c")
    for name in ("fdt", "fdt_ro", "fdt_check")
]
objects = [
    env.Object("build/boot.o", f"{riscv_dir}/boot.S"),
    env.Object("build/fdt.o", f"{riscv_dir}/fdt.c"),
    env.Object("build/sbi.o", f"{riscv_dir}/sbi.c"),
    env.Object("build/mmio.o", f"{riscv_dir}/mmio.c"),
    env.Object("build/virtio_mmio.o", "src/virtio_mmio.c"),
    env.Object("build/virtio_net.o", "src/virtio_net.c"),
    env.Object("build/net_checksum.o", "src/net/checksum.c"),
    env.Object("build/net_eth.o", "src/net/eth.c"),
    env.Object("build/net_arp.o", "src/net/arp.c"),
    env.Object("build/net_ipv4.o", "src/net/ipv4.c"),
    env.Object("build/net_icmp.o", "src/net/icmp.c"),
    env.Object("build/net_udp.o", "src/net/udp.c"),
    env.Object("build/net.o", "src/net/net.c"),
    env.Object("build/net_socket.o", "src/net_socket.c"),
    env.Object("build/ucfs.o", "src/ucfs.c"),
    env.Object("build/ucfs_alloc.o", "src/ucfs_alloc.c"),
    env.Object("build/sv39.o", f"{riscv_dir}/sv39.c"),
    env.Object("build/sv39_mmu.o", f"{riscv_dir}/sv39_mmu.c"),
    env.Object("build/timer.o", f"{riscv_dir}/timer.c"),
    env.Object("build/trap_entry.o", f"{riscv_dir}/trap.S"),
    env.Object("build/boot_memory.o", "src/boot_memory.c"),
    env.Object("build/page_pool.o", "src/page_pool.c"),
    env.Object("build/kmalloc.o", "src/kmalloc.c"),
    env.Object("build/address_space.o", "src/address_space.c"),
    env.Object("build/user_memory.o", "src/user_memory.c"),
    env.Object("build/console.o", "src/console.c"),
    env.Object("build/fd.o", "src/fd.c"),
    env.Object("build/file_io.o", "src/file_io.c"),
    env.Object("build/task.o", "src/task.c"),
    env.Object("build/task_switch.o", f"{riscv_dir}/task_switch.S"),
    memory,
    env.Object("build/kprintf.o", "src/kprintf.c"),
    *libfdt_objects,
]
trap = env.Object("build/trap.o", f"{riscv_dir}/trap.c")
abi_trap = env.Object("build/tests/abi_trap.o", f"{riscv_dir}/trap.c", CPPDEFINES=["TEST_ABI"])
common_objects = [*objects, trap]
objects = [*common_objects, env.Object("build/kernel.o", "src/kernel.c")]
user_apps = env.Object("build/user_apps.o", "src/user_apps.c")
kernel = env.Program("build/kernel.elf", [*objects, user_apps])
env.Depends(kernel, linker_script)
Default(kernel, env.CompilationDatabase("build/compile_commands.json"))

test_apps = env.Object("build/tests/user_apps.o", "src/user_apps.c", CPPDEFINES=["USER_TEST"])
test_objects = [*objects, test_apps]

# Build the fault probes only when the separate test kernel is requested.
fault_apps = []
for name in ("write_rodata", "read_guard"):
    probe = env.Object(f"build/tests/{name}.o", f"tests/{name}.S")
    app = app_env.Program(f"build/tests/{name}.elf", probe)
    app_env.Depends(app, app_linker_script)
    fault_apps.extend(app)
fault_images = env.Object("build/tests/user_images.o", "tests/user_images.S",
                          ASPPFLAGS=compile_flags + ["-DUSER_FAULT_TEST"])
env.Depends(fault_images, fault_apps)
fault_kernel = env.Program("build/tests/faults.elf", [*test_objects, fault_images])
env.Depends(fault_kernel, linker_script)

# Run each user probe in both user address spaces.
for name in ("write", "brk", "malloc", "sleep"):
    probe = env.Object(f"build/tests/user_{name}.o", f"tests/user_{name}.c")
    app = app_env.Program(f"build/tests/user_{name}.elf", [*app_support, probe])
    app_env.Depends(app, app_linker_script)
    images = env.Object(f"build/tests/{name}_images.o", "tests/user_images.S",
                        ASPPFLAGS=compile_flags + [f"-DUSER_{name.upper()}_TEST"])
    env.Depends(images, app)
    sources = [abi_trap if name == "write" and obj is trap else obj for obj in test_objects]
    test_kernel = env.Program(f"build/tests/{name}.elf", [*sources, images])
    env.Depends(test_kernel, linker_script)

# The process probe replaces its child with a distinct embedded ELF.
process_apps = []
for name in ("process_parent", "process_child"):
    probe = env.Object(f"build/tests/{name}.o", f"tests/{name}.c")
    app = app_env.Program(f"build/tests/{name}.elf", [*app_support, probe])
    app_env.Depends(app, app_linker_script)
    process_apps.extend(app)
process_images = env.Object("build/tests/process_images.o", "tests/user_images.S",
                            ASPPFLAGS=compile_flags + ["-DUSER_PROCESS_TEST"])
env.Depends(process_images, process_apps)
process_kernel = env.Program("build/tests/process.elf", [*test_objects, process_images])
env.Depends(process_kernel, linker_script)

# Only the explicit storage test kernel runs disk probes.
storage_main = env.Object("build/tests/storage_main.o", "src/kernel.c", CPPDEFINES=["STORAGE_TEST"])
storage_probe = env.Object("build/tests/storage_probe.o", "tests/storage_probe.c")
storage_kernel = env.Program("build/tests/storage.elf", [*common_objects, user_apps, storage_main, storage_probe])
env.Depends(storage_kernel, linker_script)

# Raw VirtIO-Net frame round-trip test kernel.
net_raw_main = env.Object("build/tests/net_raw_main.o", "src/kernel.c", CPPDEFINES=["NET_RAW_TEST"])
net_raw_probe = env.Object("build/tests/net_raw_probe.o", "tests/net_raw_probe.c")
net_raw_kernel = env.Program("build/tests/net_raw.elf", [*common_objects, user_apps, net_raw_main, net_raw_probe])
env.Depends(net_raw_kernel, linker_script)

# Separate probes ensure the second boot has no create/write test path.
for phase in ("write", "read"):
    probe = env.Object(f"build/tests/persist_{phase}.o", "tests/storage_persist.c",
                       CPPDEFINES=[f"PERSIST_{phase.upper()}"])
    kernel_image = env.Program(f"build/tests/persist_{phase}.elf",
                               [*common_objects, user_apps, storage_main, probe])
    env.Depends(kernel_image, linker_script)

# An explicit kernel target embeds one initial user program.
line = env.Object("build/usr/line.o", "usr/line.c")

def single_app(name, source, extra=()):
    obj = env.Object(f"build/usr/{name}.o", source)
    app = app_env.Program(f"build/usr/{name}.elf", [*app_support, line, obj, *extra])
    app_env.Depends(app, app_linker_script)
    images = env.Object(f"build/{name}_image.o", "src/initial_app.S",
                        ASPPFLAGS=compile_flags + [f"-DINITIAL_APP={name}"])
    env.Depends(images, app)
    registry = env.Object(f"build/{name}_apps.o", "src/user_apps.c",
                          CPPDEFINES=[("INITIAL_APP", name)])
    target = env.Program(f"build/{name}.elf", [*objects, images, registry])
    env.Depends(target, linker_script)


single_app("files", "tests/files.c")

input_main = env.Object("build/tests/input_main.o", "src/kernel.c", CPPDEFINES=["INPUT_TEST"])
input_probe = env.Object("build/tests/input_probe.o", "tests/input_probe.c")
input_kernel = env.Program("build/tests/input.elf", [*common_objects, user_apps, input_main, input_probe])
env.Depends(input_kernel, linker_script)
single_app("stdin_probe", "tests/stdin_probe.c")
single_app("line_probe", "tests/line_probe.c")


def disk_app(name, source=None):
    obj = env.Object(f"build/usr/{name}.o", source or f"usr/{name}.c")
    app = app_env.Program(f"build/usr/{name}.elf", [*app_support, line, obj])
    app_env.Depends(app, app_linker_script)
    strip = compiler.replace("gcc", "objcopy")
    env.Command(f"build/disk/{name}", app, f'"{strip}" --strip-all $SOURCE $TARGET')


disk_app("hello")
disk_app("ls")
disk_app("pwd")
single_app("disk_exec", "tests/disk_exec.c")
disk_app("check", "tests/check_exec.c")
single_app("disk_process", "tests/disk_process.c")
disk_app("status", "tests/disk_status.c")
disk_app("fault", "tests/disk_fault.c")
single_app("shell", "usr/shell.c", env.Object("build/usr/command.o", "usr/command.c"))
disk_app("ask", "tests/disk_input.c")
disk_app("save")
disk_app("show")
disk_app("ping")
disk_app("udp_echo")
single_app("syscall_abi", "tests/syscall_abi.c")
