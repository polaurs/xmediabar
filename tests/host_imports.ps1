# Check the whole XTS host contract, including functions not called by a given build.
param([Parameter(Mandatory)][string]$Header, [Parameter(Mandatory)][string]$Toolchain)
$ErrorActionPreference = 'Stop'
$imports = @(foreach ($line in Get-Content -LiteralPath $Header) {
    if ($line -cmatch '^XTSC_IMPORT_API .*\b(xmb_\w+)\(') { $Matches[1] }
})
$table = & "$Toolchain/bin/llvm-objdump.exe" -p "$PSScriptRoot/../build/xmbhost.dll"
if ($LASTEXITCODE -ne 0) { throw 'Failed to inspect the host DLL' }
$exports = @(foreach ($line in $table) {
    if ($line -cmatch '^\s*\d+\s+0x[\da-fA-F]+\s+(xmb_\w+)\s*$') { $Matches[1] }
})
$drift = Compare-Object $imports $exports -CaseSensitive
if (!$imports.Count -or $drift) { throw "Host declarations and DLL exports disagree: $($drift.InputObject -join ', ')" }
Write-Host "$($imports.Count) XTS imports match the host DLL exports."
