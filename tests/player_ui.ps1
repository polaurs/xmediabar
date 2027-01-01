# The test enumerates controls inside its own invisible test window only.
param([switch]$Run)
$ErrorActionPreference='Stop'
Push-Location (Split-Path -Parent $PSScriptRoot)
try {
    . ./tools/Toolchain.ps1
    $tc=Get-NativeToolchain
    $flags=Get-XmbCompileFlags
    $libs=Get-XmbSystemLibraries
    [void][IO.Directory]::CreateDirectory((Join-Path $pwd 'build/ui-fixture'))
    Invoke-XmbTool $tc.Cl ($flags+@('/MP4','/Fo:build/ui-fixture/','tests/player_ui.cpp','src/native/common.cpp',
        'src/native/desktop.cpp','src/native/accessibility.cpp','/Fe:build/XmbPlayerFixture.exe','/link')+$libs)
    if ($Run) {Invoke-XmbTool './build/XmbPlayerFixture.exe' @('--own-window')}
} finally {Pop-Location}
