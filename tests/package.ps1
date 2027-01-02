# Inspect our own XMediaBar build. Run only detection and costing in an
# isolated session. Never call InstallProduct or change the installed product.
param([Parameter(Mandatory)][string]$Msi,[Parameter(Mandatory)][string]$Zip,[Parameter(Mandatory)][string]$Version)
$ErrorActionPreference = 'Stop'
. ./tools/Msi.ps1
$msiPath = (Resolve-Path -LiteralPath $Msi).Path
$zipPath = (Resolve-Path -LiteralPath $Zip).Path
$target = Join-Path "$pwd/build/verify" ([Guid]::NewGuid().ToString('N'))
[void][IO.Directory]::CreateDirectory("$target/msi")
$expected = [ordered]@{
    XMBExe='XMediaBar.exe'; XMBHost='xmbhost.dll'; XMBLink='XMBLink.exe'; XMBHelp='START.txt'
    XMBLicense='LICENSE.txt'; XMBRuntime='XTSC.txt'
}
$notices = @{ 'LICENSE.txt'='LICENSE'; 'XTSC.txt'='docs/licenses/XTSC.txt'; 'START.txt'='docs/START.txt' }
# Check the exact portable binaries also used by the MSI. Include UTF-16
# strings with either alignment as well as plain and UTF-8 path prefixes.
$checkout = [regex]::Escape((Split-Path -Parent $PSScriptRoot))
foreach ($binary in 'XMediaBar.exe','xmbhost.dll','XMBLink.exe') {
    $bytes = [IO.File]::ReadAllBytes((Join-Path "$pwd/build/portable" $binary))
    $profilePath = '(?i)[a-z]:[\\/]Users[\\/][^\\/\x00]+[\\/]'
    foreach ($text in @([Text.Encoding]::UTF8.GetString($bytes),
                         [Text.Encoding]::Unicode.GetString($bytes),
                         [Text.Encoding]::Unicode.GetString($bytes,1,$bytes.Length-1))) {
        if ($text -match $profilePath -or $text -match $checkout) {
            throw "Local build path embedded in $binary"
        }
    }
}
foreach ($file in $notices.GetEnumerator()) {
    if ((Get-FileHash -LiteralPath $file.Value).Hash -ne (Get-FileHash -LiteralPath "build/portable/$($file.Key)").Hash) {
        throw "Missing or changed notice in portable build: $($file.Key)"
    }
}
$guide = Get-Content -LiteralPath docs/START.txt -Raw -Encoding utf8
foreach ($credit in 'https://github.com/polaurs/xmediabar','https://github.com/polaurs/XFrame','https://github.com/Yourkaikai/Melos','MITNC-1.0','GPL-3.0-or-later') {
    if (!$guide.Contains($credit)) { throw "Missing attribution in START.txt: $credit" }
}
# This release uses a single, identical notice for XMediaBar and XFrame.
$frameRoot = (Get-Content -LiteralPath xts.json -Raw | ConvertFrom-Json).dependencies.xframe.path
$frameLicense = Get-Content -LiteralPath (Join-Path $frameRoot 'LICENSE') -Raw
$appLicense = Get-Content -LiteralPath LICENSE -Raw
if ($frameLicense.Replace("`r`n","`n") -cne $appLicense.Replace("`r`n","`n")) {
    throw 'The XFrame notice has changed. Include its separate license in both packages.'
}
$installer = New-Object -ComObject WindowsInstaller.Installer
Set-MsiProperty $installer UILevel @(2)
$database = Invoke-MsiMethod $installer OpenDatabase @($msiPath,0)
$summary = Get-MsiProperty $database SummaryInformation @(0)
if ((Get-MsiProperty $summary Property @(7)) -ne 'x64;1033' -or (Get-MsiProperty $summary Property @(15)) -ne 10) {
    throw 'Expected a compressed x64 package with standard user privileges.'
}
$keys = Get-MsiColumn $database 'SELECT ~File~ FROM ~File~ ORDER BY ~Sequence~'
if (($keys -join ',') -cne ($expected.Keys -join ',')) { throw 'Cabinet/file table order mismatch.' }
if ('Signature' -notin @(Get-MsiColumn $database 'SELECT ~Name~ FROM ~_Tables~')) {
    throw 'MSI 2228: AppSearch requires the Signature table even for a raw registry lookup.'
}
if ('WinBuild' -in @(Get-MsiColumn $database 'SELECT ~Signature~ FROM ~Signature~')) {
    throw 'WinBuild must remain a raw registry lookup, not a file signature.'
}
foreach ($sequence in 'InstallUISequence','InstallExecuteSequence') {
    $actions = @(Get-MsiColumn $database "SELECT ~Action~ FROM ~$sequence~ ORDER BY ~Sequence~")
    if ([array]::IndexOf($actions,'AppSearch') -lt 0 -or
        [array]::IndexOf($actions,'AppSearch') -ge [array]::IndexOf($actions,'LaunchConditions')) {
        throw "Missing Windows build lookup before launch conditions in $sequence"
    }
}
if ('InstallFiles' -notin $actions -or 'RemoveFiles' -notin $actions -or $actions[-1] -ne 'InstallFinalize') {
    throw 'Incomplete execution sequence.'
}
$finish = "FROM ~InstallUISequence~ WHERE ~Action~='XmbReady'"
if ((Get-MsiColumn $database "SELECT ~Sequence~ $finish") -ne '-1' -or
    (Get-MsiColumn $database "SELECT ~Condition~ $finish") -ne 'UILevel = 5 AND NOT REMOVE AND NOT UPGRADINGPRODUCTCODE' -or
    'XmbReady' -in $actions) {
    throw 'Completion dialog must only follow successful interactive installs.'
}
$dialog = "FROM ~Dialog~ WHERE ~Dialog~='XmbReady'"
$controls = "FROM ~Control~ WHERE ~Dialog_~='XmbReady'"
$close = "FROM ~ControlEvent~ WHERE ~Dialog_~='XmbReady' AND ~Control_~='Finish' AND ~Event~='EndDialog'"
if ((Get-MsiColumn $database "SELECT ~Control_Default~ $dialog") -ne 'Finish' -or
    (Get-MsiColumn $database "SELECT ~Text~ $controls AND ~Control~='LaunchHint'") -notlike '*Start menu*XMediaBar*' -or
    (Get-MsiColumn $database "SELECT ~Text~ $controls AND ~Control~='Path'") -ne '[INSTALLDIR]XMediaBar.exe' -or
    (Get-MsiColumn $database "SELECT ~Argument~ $close") -ne 'Return') {
    throw 'Missing launch instructions or success button in setup.'
}
Write-Host 'Verified local path exclusion and successful interactive setup dialog.'
$view = Invoke-MsiMethod $database OpenView @("SELECT ~Data~ FROM ~_Streams~ WHERE ~Name~='payload.cab'".Replace('~',[char]96))
[void](Invoke-MsiMethod $view Execute)
$record = Invoke-MsiMethod $view Fetch
$size = Get-MsiProperty $record DataSize @(1)
$stream = Invoke-MsiMethod $record ReadStream @(1,$size,1)
[void](Invoke-MsiMethod $view Close)
[void][Runtime.InteropServices.Marshal]::FinalReleaseComObject($record)
[void][Runtime.InteropServices.Marshal]::FinalReleaseComObject($view)
[void][Runtime.InteropServices.Marshal]::FinalReleaseComObject($summary)
if ($stream.Length -ne $size) { throw 'Partial cabinet read.' }
[IO.File]::WriteAllBytes("$target/payload.cab",[Text.Encoding]::Latin1.GetBytes($stream))
$readback = & expand.exe '-F:*' "$target/payload.cab" "$target/msi"
if ($LASTEXITCODE) { throw "Cabinet expansion failed. $readback" }
[void][Runtime.InteropServices.Marshal]::FinalReleaseComObject($database)
$safe = Invoke-MsiMethod $installer OpenPackage @($msiPath,1)
try {
    if ((Get-MsiProperty $safe Property @('ProductVersion')) -ne $Version.Split('-')[0]) { throw 'Incorrect product version.' }
    if ((Get-MsiProperty $safe Property @('ALLUSERS')) -ne '') { throw 'Expected a per-user package.' }
    foreach ($action in 'AppSearch','LaunchConditions','CostInitialize','FileCost','CostFinalize') {
        $result = Invoke-MsiMethod $safe DoAction @($action)
        if ($result -ne 1) { throw "Windows Installer failed $action (result $result)" }
    }
    $winBuild = Get-MsiProperty $safe Property @('XMBBUILD')
    if ($winBuild -notmatch '^[0-9]+$' -or [int]$winBuild -lt 17763) { throw "Invalid AppSearch build: $winBuild" }
    $installDir = Get-MsiProperty $safe Property @('INSTALLDIR')
    if (!$installDir -or !(Split-Path -IsAbsolute $installDir)) { throw 'Missing MSI install directory.' }
    Write-Host "MSI AppSearch detected Windows build $winBuild. Launch conditions and costing passed."
} finally { [void][Runtime.InteropServices.Marshal]::FinalReleaseComObject($safe) }
[IO.Compression.ZipFile]::ExtractToDirectory($zipPath, "$target/portable")
foreach ($entry in $expected.GetEnumerator()) {
    $path = "build/portable/$($entry.Value)"
    $hash = (Get-FileHash -LiteralPath $path).Hash
    $msiFile = "$target/msi/$($entry.Key)"
    $zipFile = "$target/portable/$($entry.Value)"
    if ($hash -ne (Get-FileHash -LiteralPath $msiFile).Hash -or $hash -ne (Get-FileHash -LiteralPath $zipFile).Hash) {
        throw "Package differs from build output for $path"
    }
}
$start = [Diagnostics.ProcessStartInfo]::new("$target/portable/XMediaBar.exe", '--smoke')
$start.UseShellExecute = $false
$start.CreateNoWindow = $true
$start.WorkingDirectory = "$target/portable"
$process = [Diagnostics.Process]::Start($start)
try {
    if (!$process.WaitForExit(15000) -or $process.ExitCode -ne 0) { throw 'Portable GUI smoke failed.' }
} finally { $process.Dispose() }
Write-Host "Verified MSI safe-open, MSI and ZIP payload hashes, and isolated portable GUI launch."
