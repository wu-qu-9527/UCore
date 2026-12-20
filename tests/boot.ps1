param(
    [string]$Qemu = 'qemu-system-riscv64.exe',
    [int]$MemoryMiB = 128
)

$ErrorActionPreference = 'Stop'
$project = Split-Path -Parent $PSScriptRoot
if (-not (Test-Path -LiteralPath (Join-Path $project 'build/kernel.elf'))) {
    throw 'Boot test failed: build/kernel.elf is missing.'
}

$info = [Diagnostics.ProcessStartInfo]::new()
$info.FileName = (Get-Command -Name $Qemu -CommandType Application).Source
$info.WorkingDirectory = $project
$info.Arguments = "-machine virt -bios default -smp 1 -m $MemoryMiB -display none -serial stdio -monitor none -kernel build/kernel.elf"
$info.UseShellExecute = $false
$info.CreateNoWindow = $true
$info.RedirectStandardOutput = $true
$info.RedirectStandardError = $true
$process = [Diagnostics.Process]::Start($info)

try {
    $stdout = $process.StandardOutput.ReadToEndAsync()
    $stderr = $process.StandardError.ReadToEndAsync()
    if (-not $process.WaitForExit(15000)) {
        $process.Kill()
        $process.WaitForExit()
        $guestOutput = $stdout.GetAwaiter().GetResult()
        throw "Boot test failed: QEMU did not shut down.`n$guestOutput"
    }

    $guestOutput = $stdout.GetAwaiter().GetResult()
    if ($process.ExitCode -ne 0) {
        $errorOutput = $stderr.GetAwaiter().GetResult()
        throw "Boot test failed: expected a clean shutdown.`n$guestOutput`n$errorOutput"
    }
    if ($guestOutput -notmatch '(?m)^Privilege mode: S-mode\r?$') {
        throw 'Boot test failed: expected the kernel to report S-mode.'
    }

    $memoryBytes = [uint64]$MemoryMiB * 1MB
    $memoryEnd = [uint64]0x80000000L + $memoryBytes
    $expectedRegion = 'RAM region base=0x80000000 end=0x{0:x} size=0x{1:x}' -f $memoryEnd, $memoryBytes
    $expectedTotal = "RAM total $MemoryMiB MiB ($memoryBytes bytes)"
    $guestLines = $guestOutput -split '\r?\n'
    if ($guestLines -cnotcontains $expectedRegion -or $guestLines -cnotcontains $expectedTotal) {
        throw "Boot test failed: expected the kernel to report $MemoryMiB MiB from the device tree.`n$guestOutput"
    }

    $poolLog = [regex]::Match($guestOutput, '(?m)^Physical page pool initialized pages=([1-9][0-9]*)\r?$')
    if (-not $poolLog.Success -or [Convert]::ToUInt64($poolLog.Groups[1].Value) * 4KB -ge $memoryBytes) {
        throw "Boot test failed: expected a physical page pool that excludes reserved RAM.`n$guestOutput"
    }

    $pageTableLog = [regex]::Match($guestOutput, '(?m)^Sv39 initialized root=0x([0-9a-f]+)\r?$')
    if (-not $pageTableLog.Success) {
        throw "Boot test failed: expected an initialized Sv39 root page table.`n$guestOutput"
    }
    $rootAddress = [Convert]::ToUInt64($pageTableLog.Groups[1].Value, 16)
    if ($rootAddress -lt 0x80200000L -or $rootAddress -ge $memoryEnd -or $rootAddress % 4KB -ne 0) {
        throw "Boot test failed: Sv39 root page table is outside kernel RAM or unaligned.`n$guestOutput"
    }

    $expectedSatp = ([uint64]8 -shl 60) -bor ($rootAddress -shr 12)
    $enabledLine = 'Sv39 enabled satp=0x{0:x}' -f $expectedSatp
    $enabledIndex = [Array]::IndexOf($guestLines, $enabledLine)
    if ($enabledIndex -lt 0) {
        throw "Boot test failed: expected Sv39 to be active before device probing.`n$guestOutput"
    }
    if ($guestLines[$enabledIndex + 1] -cne 'VirtIO block device absent') {
        throw "Boot test failed: expected no modern VirtIO disk.`n$guestOutput"
    }
    $remaining = @($guestLines | Select-Object -Skip ($enabledIndex + 2) | Where-Object { $_ -ne '' })
    if ($remaining.Count -ne 1 -or $remaining[0] -cne 'Shutdown.') {
        throw "Boot test failed: expected shutdown without user tasks.`n$guestOutput"
    }

    Write-Output "Boot test passed: S-mode, $MemoryMiB MiB RAM, Sv39 and clean shutdown."
} finally {
    $process.Dispose()
}
