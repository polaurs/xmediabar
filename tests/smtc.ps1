# Optional, separate from offline tests. The active variant targets its own silent publisher.
param([ValidateSet('build','passive','own-session')][string]$Mode='build')
$ErrorActionPreference='Stop'
Push-Location (Split-Path -Parent $PSScriptRoot)
try {
    . ./tools/Toolchain.ps1
    $tc=Get-NativeToolchain
    [void][IO.Directory]::CreateDirectory((Join-Path $pwd 'build/fixture'))
    $cc=Get-XmbCompileFlags
    $libs=Get-XmbSystemLibraries
    Invoke-XmbTool $tc.Cl ($cc+@('/MP4','/Fo:build/fixture/','tests/smtc.cpp','src/native/common.cpp','src/native/image.cpp','src/native/media.cpp','/Fe:build/xmbfixture.exe','/link')+$libs)
    if ($Mode -ne 'build') { Invoke-XmbTool './build/xmbfixture.exe' @("--$Mode") }
    if ($Mode -eq 'own-session') {
        Invoke-XmbTool './build/xmbfixture.exe' @('--delayed-image')
        Invoke-XmbTool './build/xmbfixture.exe' @('--delayed-controls')
        Copy-Item -LiteralPath 'build/xmbfixture.exe' -Destination 'build/XmbCloudMusicClockFixture.exe' -Force
        Invoke-XmbTool './build/XmbCloudMusicClockFixture.exe' @('--clock-restart')
    }
} finally { Pop-Location }
