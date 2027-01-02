# -IslandMenu runs on a separate desktop. -Run and -Positions are visible.
# All previews are silent and have no live player connection.
param([switch]$Run,[switch]$Positions,[switch]$IslandMenu)
$ErrorActionPreference='Stop'
Push-Location (Split-Path -Parent $PSScriptRoot)
try {
    . ./tools/Toolchain.ps1
    $tc=Get-NativeToolchain
    $flags=Get-XmbCompileFlags
    $libs=Get-XmbSystemLibraries
    Invoke-XmbTool $tc.Cl ($flags+@('/Fo:build/preview.obj','tests/preview.cpp','build/obj/placement.obj',
        'build/obj/common.obj','/Fe:build/XmbPreviewTest.exe','/link')+$libs)
    if ($Run) {Invoke-XmbTool './build/XmbPreviewTest.exe' @()}
    if ($Positions) {Invoke-XmbTool './build/XmbPreviewTest.exe' @('--positions')}
    if ($IslandMenu) {Invoke-XmbTool './build/XmbPreviewTest.exe' @('--island-menu')}
} finally {Pop-Location}
