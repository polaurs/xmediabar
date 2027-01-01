#requires -Version 7.2
# Compare whole-program and split Release builds using the same locked inputs.
# A second v116+ compiler (e.g. stage3) is optional.
[CmdletBinding()]
param(
    [string]$Compiler = 'xtsc',
    [string]$SplitCompiler = $Compiler
)
$ErrorActionPreference='Stop'

# Read the XTS allocator counters only. Native GUI and driver allocations
# are outside this measurement and are covered separately by the stress test.
function Invoke-XmbMeasuredUi([string[]]$Options) {
    $output = & ./build/XMediaBar.Metrics.exe @Options 2>&1
    $status = $LASTEXITCODE
    $metrics = $null
    foreach ($line in $output) {
        if ("$line".StartsWith('{"memory":')) { $metrics = "$line" | ConvertFrom-Json }
        else { Write-Host $line }
    }
    if ($status -ne 0) { throw "XMediaBar $Options failed with exit code $status" }
    if ($null -eq $metrics.memory.allocatedBytes) { throw "Missing XTS memory metrics for $Options" }
    if ($metrics.memory.allocatedBytes -ne 0) {
        throw "Unexpected XTS heap allocations for $Options ($($metrics.memory.allocatedBytes) bytes)"
    }
    Write-Host "XTS heap allocations for $Options were zero"
}

Push-Location (Split-Path -Parent $PSScriptRoot)
try {
    $hashes = @{}
    foreach ($entry in @(@{id='whole'; exe=$Compiler},@{id='split'; exe=$SplitCompiler})) {
        ./build.ps1 measure -Compiler $entry.exe -WholeProgram:($entry.id -eq 'whole')
        Invoke-XmbMeasuredUi @('--exercise')
        $dir = "build/compare/$($entry.id)"
        $stamp = [datetime]::UtcNow
        Invoke-XmbMeasuredUi @('--render-all','--output',$dir)
        ./tests/frames.ps1 -Folder $dir -Since $stamp
        $images = Get-ChildItem -LiteralPath $dir -Filter '*.png' | Where-Object LastWriteTimeUtc -ge $stamp
        $files = @{}
        foreach ($image in $images) { $files[$image.Name] = (Get-FileHash -LiteralPath $image.FullName).Hash }
        $hashes[$entry.id] = $files
    }
    if ($hashes.whole.Count -ne $hashes.split.Count) { throw 'Different image counts' }
    foreach ($name in $hashes.whole.Keys) {
        if ($hashes.whole[$name] -ne $hashes.split[$name]) { throw "Compiler output differs in $name" }
    }
    Write-Host "Identical PNG files in whole-program and split builds: $($hashes.whole.Count)"
} finally { Pop-Location }
