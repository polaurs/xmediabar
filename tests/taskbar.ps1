param([switch]$Run)
$ErrorActionPreference='Stop'
Push-Location (Split-Path -Parent $PSScriptRoot)
try {
    . ./tools/Toolchain.ps1
    $tc=Get-NativeToolchain
    $flags=Get-XmbCompileFlags
    $libs=Get-XmbSystemLibraries
    [void][IO.Directory]::CreateDirectory((Join-Path $pwd 'build/shell-fixture'))
    Invoke-XmbTool $tc.Cl ($flags+@('/MP3','/Fo:build/shell-fixture/','tests/taskbar.cpp','src/native/common.cpp',
        'src/native/placement.cpp','/Fe:build/XmbTaskbarProbe.exe','/link')+$libs)
    if ($Run) {Invoke-XmbTool './build/XmbTaskbarProbe.exe' @()}
} finally {Pop-Location}
