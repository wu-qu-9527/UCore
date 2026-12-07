param([string]$Compiler = 'riscv64-unknown-elf-gcc.exe')

$ErrorActionPreference = 'Stop'
$gcc = (Get-Command -Name $Compiler -CommandType Application).Source
$scons = (Get-Command -Name 'scons' -CommandType Application -ErrorAction SilentlyContinue).Source
if (-not $scons) {
    throw 'SCons is missing. Load env.ps1 and install mingw-w64-ucrt-x86_64-scons in the project MSYS2.'
}

Push-Location -LiteralPath $PSScriptRoot
try {
    & $scons "COMPILER=$gcc"
    if ($LASTEXITCODE -ne 0) {
        throw "Kernel build failed (SCons exit code $LASTEXITCODE)."
    }
} finally {
    Pop-Location
}
