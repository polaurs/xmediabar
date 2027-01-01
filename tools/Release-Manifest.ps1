# Generate this after packaging and, for a signed release, after signing.
param([Parameter(Mandatory)][string]$Version,[string]$Directory='dist')
$ErrorActionPreference='Stop'
if ($Version -cnotmatch '^[0-9]+\.[0-9]+\.[0-9]+(-(dev|beta))?$'){throw 'Bad release version'}
$release=[ordered]@{schema=1; product='XMediaBar'; platform='win-x64'; version=$Version}
$hashes=foreach($kind in 'msi','zip') {
    $item=Get-Item -LiteralPath (Join-Path $Directory "XMediaBar-$Version-win-x64.$kind")
    if(!$item.Length -or $item.Length -gt 16MB){throw 'Unexpected package size'}
    $digest=(Get-FileHash -LiteralPath $item.FullName -Algorithm SHA256).Hash.ToLowerInvariant()
    $release[$kind]=[ordered]@{file=$item.Name; bytes=$item.Length; sha256=$digest}
    "$digest  $($item.Name)"
}
$path=Join-Path $Directory 'XMediaBar-win-x64.json'
$release | ConvertTo-Json -Depth 4 | Set-Content -LiteralPath $path -Encoding utf8NoBOM
$digest=(Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash.ToLowerInvariant()
$hashes+="$digest  XMediaBar-win-x64.json"
Set-Content -LiteralPath (Join-Path $Directory 'SHA256SUMS.txt') -Value $hashes -Encoding ascii
$hashes
