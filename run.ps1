param([string]$Qemu = 'qemu-system-riscv64.exe')

$ErrorActionPreference = 'Stop'
$kernelPath = Join-Path $PSScriptRoot 'build/kernel.elf'
if (-not (Test-Path -LiteralPath $kernelPath -PathType Leaf)) {
    throw 'Kernel image is missing. Run .\build.ps1 first.'
}

$qemuExe = (Get-Command -Name $Qemu -CommandType Application).Source
& $qemuExe -machine virt -bios default -smp 1 -nographic -kernel $kernelPath
if ($LASTEXITCODE -ne 0) {
    throw "QEMU failed (exit code $LASTEXITCODE)."
}
