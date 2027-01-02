#requires -Version 7.2
# Read-only. Use a trusted checkout for the public key, never the download folder.
[CmdletBinding()]
param([string]$Directory='dist',[string]$Version)
$ErrorActionPreference='Stop'
. "$PSScriptRoot/Update-Signing.ps1"
$path = (Resolve-Path -LiteralPath $Directory).ProviderPath
$json = Join-Path $path 'XMediaBar-win-x64.json'
$length = (Get-Item -LiteralPath $json).Length
if ($length -lt 1 -or $length -gt 32768 -or
    (Get-Item -LiteralPath "$json.sig").Length -ne 64) { throw 'Unexpected manifest or signature length.' }
$document = [IO.File]::ReadAllBytes($json)
if (!(Test-XmbUpdateSignature $document ([IO.File]::ReadAllBytes("$json.sig")))) {
    throw 'Invalid XMediaBar update signature.'
}
$release = [Text.Encoding]::UTF8.GetString($document) | ConvertFrom-Json
if ($release.schema -ne 1 -or $release.product -cne 'XMediaBar' -or $release.platform -cne 'win-x64' -or
    $release.version -cnotmatch '^(0|[1-9][0-9]{0,2})\.(0|[1-9][0-9]{0,2})\.(0|[1-9][0-9]{0,4})(-(dev|beta))?$' -or
    ($Version -and $Version -cne $release.version)) { throw 'Unexpected release identity.' }
foreach ($kind in 'msi','zip') {
    $item = $release.$kind
    $name = "XMediaBar-$($release.version)-win-x64.$kind"
    if ($item.file -cne $name) { throw "Unexpected $kind name." }
    $file = Get-Item -LiteralPath (Join-Path $path $name)
    if ($file.Length -lt 1 -or $file.Length -gt 16MB -or $file.Length -ne $item.bytes -or
        (Get-FileHash -LiteralPath $file.FullName -Algorithm SHA256).Hash -ine $item.sha256) {
        throw "Size or SHA-256 mismatch for $name."
    }
}
Write-Host "Verified XMediaBar $($release.version) win-x64 update signature, MSI and ZIP hashes."
