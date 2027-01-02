# All changes to the binaries, including any Authenticode signatures, come first.
param([Parameter(Mandatory)][string]$Version,[string]$Directory='dist')
$ErrorActionPreference='Stop'
. "$PSScriptRoot/Update-Signing.ps1"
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
$document=[Text.Encoding]::UTF8.GetBytes(($release | ConvertTo-Json -Depth 4) + "`n")
$signature=New-XmbUpdateSignature $document
[IO.File]::WriteAllBytes([IO.Path]::GetFullPath($path,$pwd.Path),$document)
[IO.File]::WriteAllBytes([IO.Path]::GetFullPath("$path.sig",$pwd.Path),$signature)
foreach($file in @($path,"$path.sig")) {
    $digest=(Get-FileHash -LiteralPath $file -Algorithm SHA256).Hash.ToLowerInvariant()
    $hashes+="$digest  $(Split-Path $file -Leaf)"
}
Set-Content -LiteralPath (Join-Path $Directory 'SHA256SUMS.txt') -Value $hashes -Encoding ascii
$hashes
