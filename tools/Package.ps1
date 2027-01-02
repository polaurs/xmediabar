param([Parameter(Mandatory)][string]$Version)
$ErrorActionPreference='Stop'
$base="XMediaBar-$Version-win-x64"
[void][IO.Directory]::CreateDirectory("$pwd/build/portable")
[void][IO.Directory]::CreateDirectory("$pwd/dist")
$zip="dist/$base.zip"
$msi="dist/$base.msi"
$files = [ordered]@{
    'XMediaBar.exe' = 'build/XMediaBar.exe'
    'xmbhost.dll' = 'build/xmbhost.dll'
    'XMBLink.exe' = 'build/XMBLink.exe'
    'START.txt' = 'docs/START.txt'
    'LICENSE.txt' = 'LICENSE'
    'XTSC.txt' = 'docs/licenses/XTSC.txt'
}
$portable = foreach ($file in $files.GetEnumerator()) {
    $destination = Join-Path 'build/portable' $file.Key
    Copy-Item -LiteralPath $file.Value -Destination $destination -Force
    $destination
}
Compress-Archive -LiteralPath $portable -DestinationPath $zip -CompressionLevel Optimal -Force
./tools/New-Msi.ps1 -Version $Version -Output $msi
./tests/package.ps1 -Msi $msi -Zip $zip -Version $Version
./tools/Release-Manifest.ps1 -Version $Version
./tools/Verify-Release.ps1 -Version $Version
& ./build/releases.exe dist/XMediaBar-win-x64.json
if ($LASTEXITCODE -ne 0) {throw "Release manifest verification failed ($LASTEXITCODE)"}
