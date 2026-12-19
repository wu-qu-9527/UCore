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
$info.Arguments = "-machine virt -bios default -smp 1 -m $MemoryMiB -icount shift=8 -display none -serial stdio -monitor none -kernel build/kernel.elf"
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
        throw "Boot test failed: expected Sv39 to be active before entering U-mode.`n$guestOutput"
    }
    if ($guestLines[$enabledIndex + 1] -cne 'VirtIO block device absent') {
        throw "Boot test failed: expected no modern VirtIO disk.`n$guestOutput"
    }
    $appLines = $guestLines | Select-Object -Skip ($enabledIndex + 2) | Where-Object { $_ -ne '' }
    $loadFields = ' entry=0x[0-9a-f]+ segments=3 pages=[1-9][0-9]*$'
    if ($appLines.Count -lt 2 -or $appLines[0] -cnotmatch ('^Loaded user ELF: print_a' + $loadFields) -or
        $appLines[1] -cnotmatch ('^Loaded user ELF: print_b' + $loadFields) -or
        ($appLines | Select-Object -Skip 2 | Where-Object { $_ -clike '*Loaded user ELF:*' })) {
        throw "Boot test failed: expected each user ELF to load once before scheduling.`n$guestOutput"
    }
    $appLines = $appLines | Select-Object -Skip 2
    # App characters can share a line with the kernel's exit message.
    $letters = ($appLines | ForEach-Object { [regex]::Match($_, '^[AB]+').Value }) -join ''
    $messages = $appLines | ForEach-Object { $_ -creplace '^[AB]+', '' } | Where-Object { $_ -ne '' }
    $expectedMessages = @(
        'Shutdown.'
        'U-mode print_a exited with status 0'
        'U-mode print_b exited with status 0'
    )
    if (-not $appLines -or $appLines[-1] -cne 'Shutdown.' -or
        (($messages | Sort-Object) -join "`n") -cne ($expectedMessages -join "`n")) {
        throw "Boot test failed: expected both apps to exit successfully before shutdown.`n$guestOutput"
    }
    if ([regex]::Matches($letters, 'A').Count -ne 10000 -or [regex]::Matches($letters, 'B').Count -ne 10000) {
        throw "Boot test failed: expected 10000 A characters and 10000 B characters.`n$guestOutput"
    }
    if ($letters -cnotmatch 'AB+A+B') {
        throw "Boot test failed: expected both apps to resume after timer preemption.`n$guestOutput"
    }

    Write-Output "Boot test passed: S-mode, $MemoryMiB MiB RAM, one load per ELF, and isolated user stacks across preemption."
} finally {
    $process.Dispose()
}
