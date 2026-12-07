$toolBin = Join-Path $PSScriptRoot '.tools\msys64\ucrt64\bin'
$msysBin = Join-Path $PSScriptRoot '.tools\msys64\usr\bin'

foreach ($tool in 'riscv64-unknown-elf-gcc.exe', 'qemu-system-riscv64.exe') {
    $toolPath = Join-Path $toolBin $tool
    if (-not (Test-Path -LiteralPath $toolPath -PathType Leaf)) {
        throw "Project tool not found: $toolPath"
    }
}

$pathEntries = @($env:Path -split ';' | Where-Object { $_ -and $_ -ne $toolBin -and $_ -ne $msysBin })
$env:Path = (@($toolBin, $msysBin) + $pathEntries) -join ';'

Write-Host 'RISC-V GCC, QEMU, and MSYS2 tools are on PATH for this PowerShell session.'
