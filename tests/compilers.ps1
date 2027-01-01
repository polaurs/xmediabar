#requires -Version 7.2
# Exercise the same UI with the last pre-package bootstrap and a package-aware
# compiler. Only deterministic, off-screen demo data is used in this test.
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$PackageCompiler,
    [string]$LegacyCompiler = 'xtsc'
)
$ErrorActionPreference='Stop'
$modern = (Get-Command $PackageCompiler -CommandType Application).Source
$legacy = (Get-Command $LegacyCompiler -CommandType Application).Source
if (!(& $modern --help | Out-String).Contains('--locked')) { throw 'Package compiler must support --locked' }
if ((& $legacy --help | Out-String).Contains('--locked')) { throw 'Pass a pre-package compiler as -LegacyCompiler' }
Push-Location (Split-Path -Parent $PSScriptRoot)
try {
    . ./tools/Toolchain.ps1
    $hashes = @{}
    foreach ($entry in @(@{id='legacy'; exe=$legacy},@{id='packages'; exe=$modern})) {
        ./build.ps1 build -Compiler $entry.exe
        Invoke-XmbTool './build/XMediaBar.Cli.exe' @('--exercise')
        $dir = "build/compare/$($entry.id)"
        $stamp = [datetime]::UtcNow
        Invoke-XmbTool './build/XMediaBar.Cli.exe' @('--render-all','--output',$dir)
        ./tests/frames.ps1 -Folder $dir -Since $stamp
        $images = Get-ChildItem -LiteralPath $dir -Filter '*.png' | Where-Object LastWriteTimeUtc -ge $stamp
        $files = @{}
        foreach ($image in $images) { $files[$image.Name] = (Get-FileHash -LiteralPath $image.FullName).Hash }
        $hashes[$entry.id] = $files
    }
    foreach ($name in $hashes.legacy.Keys) {
        if ($hashes.legacy[$name] -ne $hashes.packages[$name]) { throw "Compiler output differs in $name" }
    }
    Write-Host "Identical PNG files with legacy and locked imports: $($hashes.legacy.Count)"
} finally { Pop-Location }
