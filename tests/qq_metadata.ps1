# Explicitly opt in with -Run to query the public music directory for "Mozart".
# This is intentionally not part of build.ps1 test or package.
param([switch]$Run)
$ErrorActionPreference='Stop'
Push-Location (Split-Path -Parent $PSScriptRoot)
try {
    . ./tools/Toolchain.ps1
    $tc=Get-NativeToolchain
    $flags=Get-XmbCompileFlags
    $libraries=Get-XmbSystemLibraries
    $modules=@('common','lyrics','qq_lyrics','lyric_catalog','http') | ForEach-Object { "build/obj/$_.obj" }
    Invoke-XmbTool $tc.Cl ($flags + @('/Fo:build/qq_metadata.obj','tests/qq_metadata.cpp','/Fe:build/qq_metadata.exe') + $modules + @('/link') + $libraries)
    if($Run) { Invoke-XmbTool './build/qq_metadata.exe' @() }
} finally { Pop-Location }
