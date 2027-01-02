# Test a disposable identity without consulting the publishing profile.
$ErrorActionPreference = 'Stop'
$sandbox = Join-Path ([IO.Path]::GetTempPath()) "xmb-signer-$([guid]::NewGuid())"
$tools = Join-Path $sandbox 'tools'
$resources = Join-Path $sandbox 'resources'
$keyFile = Join-Path $sandbox 'temporary.dpapi'
$pin = Join-Path $resources 'update-p256.pub'
$json = Join-Path $sandbox 'XMediaBar-win-x64.json'
$version = '1.2.3-beta'
$base = "XMediaBar-$version-win-x64"
try {
    [void][IO.Directory]::CreateDirectory($tools)
    [void][IO.Directory]::CreateDirectory($resources)
    Copy-Item -LiteralPath ./tools/Update-Signing.ps1,./tools/Verify-Release.ps1 -Destination $tools
    . "$tools/Update-Signing.ps1"
    function Get-XmbUpdateKeyFile { return $keyFile }
    New-XmbUpdateIdentity 6>$null
    if (!(Test-Path -LiteralPath $keyFile) -or !(Test-Path -LiteralPath $pin)) { throw 'Missing test identity.' }
    try { New-XmbUpdateIdentity; throw 'Overwrote the test identity.' }
    catch { if ($_.Exception.Message -notmatch 'already exists') { throw } }
    $release = @{schema=1; product='XMediaBar'; platform='win-x64'; version=$version}
    foreach ($kind in 'msi','zip') {
        $file = Join-Path $sandbox "$base.$kind"
        [IO.File]::WriteAllText($file,"fixture $kind")
        $release[$kind] = @{file="$base.$kind"; bytes=(Get-Item -LiteralPath $file).Length; sha256=(Get-FileHash -LiteralPath $file).Hash}
    }
    $data = [Text.Encoding]::UTF8.GetBytes(($release | ConvertTo-Json))
    $signature = New-XmbUpdateSignature $data
    [IO.File]::WriteAllBytes($json,$data)
    [IO.File]::WriteAllBytes("$json.sig",$signature)
    [IO.File]::Delete($keyFile)
    & "$tools/Verify-Release.ps1" -Directory $sandbox -Version $version 6>$null
    try { & "$tools/Verify-Release.ps1" -Directory $sandbox -Version '1.2.2-beta'; throw 'Accepted another release.' }
    catch { if ($_.Exception.Message -notmatch 'Unexpected release identity') { throw } }
    [IO.File]::WriteAllText("$sandbox/$base.zip",'fixture bad')
    try { & "$tools/Verify-Release.ps1" -Directory $sandbox; throw 'Accepted a modified archive.' }
    catch { if ($_.Exception.Message -notmatch 'mismatch') { throw } }
    $signature[0] = $signature[0] -bxor 1
    [IO.File]::WriteAllBytes("$json.sig",$signature)
    try { & "$tools/Verify-Release.ps1" -Directory $sandbox; throw 'Accepted a modified signature.' }
    catch { if ($_.Exception.Message -notmatch 'Invalid XMediaBar update signature') { throw } }
    Write-Host 'Disposable publisher: DPAPI, duplicate protection, public verification and rejection checks passed.'
} finally {
    foreach ($file in $keyFile,$pin,$json,"$json.sig","$sandbox/$base.zip","$sandbox/$base.msi",
        "$tools/Update-Signing.ps1","$tools/Verify-Release.ps1") { [IO.File]::Delete($file) }
    foreach ($dir in $tools,$resources,$sandbox) {
        if ([IO.Directory]::Exists($dir)) { [IO.Directory]::Delete($dir) }
    }
}
