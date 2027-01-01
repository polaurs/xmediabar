# Explicit opt-in. Either toggle Start and Search, or request one verified blank-area click.
param([switch]$Run,[int]$Observe=0,[switch]$BlankClick)
$ErrorActionPreference='Stop'
Push-Location (Split-Path -Parent $PSScriptRoot)
try {
    . ./tools/Toolchain.ps1
    $tc=Get-NativeToolchain
    $flags=Get-XmbCompileFlags
    $libs=Get-XmbSystemLibraries
    Invoke-XmbTool $tc.Cl ($flags+@('/Fo:build/shell_behavior.obj','tests/shell_behavior.cpp',
        'build/obj/placement.obj','build/obj/common.obj','/Fe:build/ShellBehavior.exe','/link')+$libs)
    if ($Run) {
        if ($BlankClick) {Invoke-XmbTool './build/ShellBehavior.exe' @('--blank-click')}
        elseif ($Observe -gt 0) {
            if ((Get-Process -Id $Observe).Name -ne 'XMediaBar') {throw 'Expected XMediaBar only'}
            Invoke-XmbTool './build/ShellBehavior.exe' @('--observe',"$Observe")
        } else {Invoke-XmbTool './build/ShellBehavior.exe' @('--preview')}
    }
} finally {Pop-Location}
